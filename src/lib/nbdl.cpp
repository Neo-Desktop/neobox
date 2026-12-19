/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * nbdl.cpp - The download engine of the "wget" and "aria2c" applets.
 *
 * WinInet does the HTTP, HTTPS and FTP work, with the proxy settings of
 * Internet Explorer. WinInet comes with Internet Explorer 3 and later,
 * thus the engine also operates on Windows 95. The TLS versions are
 * those of the Windows version: old versions cannot open many HTTPS
 * sites of today.
 *
 * A file with a known size on a server that accepts ranges can come
 * through several connections at the same time. Each connection gets
 * one segment of the file and writes it at its offset.
 */
#include "nbdl.h"

#include <stdio.h>
#include <string.h>
#include <windows.h>
#include <wininet.h>

#include "nbhash.h"
#include "nbutil.h"

#define DL_BUF 65536           /* Bytes of one read. */
#define DL_MIN_SEGMENT 262144  /* The smallest segment for a parallel download. */
#define DL_MAX_CONNS 16        /* The most connections for one file. */
#define DL_MAX_JOBS 16         /* The most files at the same time. */
#define DL_MAX_URL 2048

/* The WinInet functions, from wininet.dll at run time. */
static struct {
    decltype(&InternetOpenA) open;
    decltype(&InternetConnectA) connect;
    decltype(&HttpOpenRequestA) request;
    decltype(&HttpSendRequestA) send;
    decltype(&HttpQueryInfoA) query;
    decltype(&InternetReadFile) read;
    decltype(&InternetCloseHandle) close;
    decltype(&InternetCrackUrlA) crack;
    decltype(&InternetOpenUrlA) open_url;
    decltype(&InternetSetOptionA) set_option;
    decltype(&InternetQueryOptionA) query_option;
} wi;

/* The options of one run. */
struct dl_opts {
    int style;               /* NB_DL_WGET or NB_DL_ARIA2. */
    const char *out;         /* The output name, or NULL. */
    const char *dir;         /* The output folder, or NULL. */
    const char *input;       /* A file with URLs, or NULL. */
    const char *agent;       /* The User-Agent. */
    char headers[2048];      /* More request headers, each with CR LF. */
    unsigned long conns;     /* Connections for one file. */
    unsigned long jobs;      /* Files at the same time. */
    unsigned long tries;     /* Tries for each request. */
    unsigned long timeout;   /* Seconds; 0 keeps the WinInet default. */
    BOOL quiet;              /* No progress. */
    BOOL resume;             /* Continue a partial file. */
    BOOL insecure;           /* Accept certificate errors. */
    BOOL disposition;        /* Use the Content-Disposition file name. */
    char sum_type[16];       /* "md5", "sha-1" or "sha-256", or empty. */
    char sum_hex[72];        /* The expected digest. */
};

/* One file to get. */
struct dl_task {
    char url[DL_MAX_URL];    /* The URL. */
    char path[MAX_PATH];     /* The output path, when known. */
    const char *out;         /* The output name for this URL, or NULL. */
    ULONGLONG size;          /* The size, or 0 if not known. */
    DWORD ms;                /* The time of the download. */
    int result;              /* The exit code of this file. */
};

/* The shared state of the segments of one file. */
struct dl_file {
    const struct dl_opts *o;
    HINTERNET session;
    const char *url;
    HANDLE h;                /* The output file. */
    CRITICAL_SECTION lock;   /* Serializes the seek and write pairs. */
    ULONGLONG done;          /* Bytes written, read under lock. */
    volatile LONG failed;    /* A segment failed. */
    int error;               /* The exit code of the failure. */
};

/* One segment of a file. */
struct dl_segment {
    struct dl_file *f;
    ULONGLONG from, to;      /* The byte range, to is exclusive. */
    HINTERNET req;           /* An open request for the first segment, or NULL. */
    HINTERNET conn;          /* Its connection handle, or NULL. */
};

/*
 * Loads the WinInet functions. Returns FALSE if Windows has no WinInet.
 */
static BOOL dl_load_api(void)
{
#define DL_GET(f, n) (wi.f = (decltype(wi.f))(void *)nb_proc("wininet.dll", n)) != NULL
    return DL_GET(open, "InternetOpenA") && DL_GET(connect, "InternetConnectA") &&
           DL_GET(request, "HttpOpenRequestA") && DL_GET(send, "HttpSendRequestA") &&
           DL_GET(query, "HttpQueryInfoA") && DL_GET(read, "InternetReadFile") &&
           DL_GET(close, "InternetCloseHandle") && DL_GET(crack, "InternetCrackUrlA") &&
           DL_GET(open_url, "InternetOpenUrlA") && DL_GET(set_option, "InternetSetOptionA") &&
           DL_GET(query_option, "InternetQueryOptionA");
#undef DL_GET
}

/*
 * Reads a decimal 64-bit number. Returns FALSE if text is not a number.
 */
static BOOL dl_parse_u64(const char *text, ULONGLONG *out)
{
    ULONGLONG v = 0;

    if (*text < '0' || *text > '9')
        return FALSE;
    while (*text >= '0' && *text <= '9')
        v = v * 10 + (ULONGLONG)(*text++ - '0');
    *out = v;
    return *text == '\0' || *text == '\r' || *text == '\n' || *text == ' ';
}

/*
 * Writes a 64-bit number in decimal into out (at least 21 bytes).
 */
static void dl_u64(ULONGLONG v, char *out)
{
    char tmp[24];
    int n = 0;

    do {
        tmp[n++] = (char)('0' + v % 10);
        v /= 10;
    } while (v > 0);
    while (n > 0)
        *out++ = tmp[--n];
    *out = '\0';
}

/*
 * Gives the value of a hexadecimal digit, or -1.
 */
static int dl_hex_digit(char c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    return -1;
}

/*
 * Writes a network error for url. Gives a short text for the common
 * WinInet errors, else the message text of WinInet or of Windows.
 */
static void dl_error(const struct dl_opts *o, const char *url, DWORD err)
{
    static const struct {
        DWORD code;
        const char *text;
    } known[] = {
        {12002, "the connection timed out"},
        {12005, "the URL is not valid"},
        {12006, "the URL scheme is not supported"},
        {12007, "the host name is not found"},
        {12029, "cannot connect to the server"},
        {12030, "the server closed the connection"},
        {12038, "the certificate has another host name (use --no-check-certificate)"},
        {12037, "the certificate has expired (use --no-check-certificate)"},
        {12045, "the certificate authority is not trusted (use --no-check-certificate)"},
        {12157, "the secure channel failed: this Windows has no TLS version that the server "
                "accepts"},
        {12175, "the secure channel failed: this Windows has no TLS version that the server "
                "accepts"},
    };
    const char *applet = o->style == NB_DL_ARIA2 ? "aria2c" : "wget";
    char msg[512];
    DWORD n;
    size_t i;

    for (i = 0; i < sizeof known / sizeof known[0]; i++)
        if (known[i].code == err) {
            fprintf(stderr, "%s: %s: %s (error %lu)\n", applet, url, known[i].text,
                    (unsigned long)err);
            return;
        }
    n = FormatMessageA(FORMAT_MESSAGE_FROM_HMODULE | FORMAT_MESSAGE_IGNORE_INSERTS,
                       GetModuleHandleA("wininet.dll"), err, 0, msg, sizeof msg, NULL);
    while (n > 0 && (msg[n - 1] == '\r' || msg[n - 1] == '\n' || msg[n - 1] == ' '))
        msg[--n] = '\0';
    if (n > 0)
        fprintf(stderr, "%s: %s: %s (error %lu)\n", applet, url, msg, (unsigned long)err);
    else
        nb_win_error(applet, url, err);
}

/*
 * Writes a byte count with a unit (B, KiB, MiB, GiB) into out.
 */
static void dl_bytes(ULONGLONG n, char *out)
{
    static const char *const units[] = {"B", "KiB", "MiB", "GiB", "TiB"};
    double v = (double)(LONGLONG)n;
    int u = 0;

    while (v >= 1024 && u < 4) {
        v /= 1024;
        u++;
    }
    if (u == 0)
        sprintf(out, "%lu%s", (unsigned long)n, units[0]);
    else
        sprintf(out, "%.1f%s", v, units[u]);
}

/*
 * Gets a numeric HTTP header of a request. Returns FALSE if there is
 * no such header.
 */
static BOOL dl_header_u64(HINTERNET req, DWORD id, ULONGLONG *out)
{
    char buf[64];
    DWORD len = sizeof buf - 1, index = 0;

    if (!wi.query(req, id, buf, &len, &index))
        return FALSE;
    buf[len] = '\0';
    return dl_parse_u64(buf, out);
}

/*
 * Gets a text HTTP header of a request into out. Returns FALSE if
 * there is no such header.
 */
static BOOL dl_header(HINTERNET req, DWORD id, char *out, DWORD size)
{
    DWORD len = size - 1, index = 0;

    if (!wi.query(req, id, out, &len, &index))
        return FALSE;
    out[len] = '\0';
    return TRUE;
}

/*
 * Gets the HTTP status of a request, or 0 for FTP and other schemes.
 */
static DWORD dl_status(HINTERNET req)
{
    DWORD status = 0, len = sizeof status, index = 0;

    if (!wi.query(req, HTTP_QUERY_STATUS_CODE | HTTP_QUERY_FLAG_NUMBER, &status, &len, &index))
        return 0;
    return status;
}

/*
 * Opens a GET request for url. With to > from, asks for the byte range
 * [from, to). With to == 0 and from > 0, asks for the rest of the file
 * from from. Returns 0 or a WinInet error code. *conn and *req get the
 * handles. *conn is NULL for an FTP URL.
 */
static DWORD dl_request(const struct dl_opts *o, HINTERNET session, const char *url,
                        ULONGLONG from, ULONGLONG to, HINTERNET *conn, HINTERNET *req)
{
    URL_COMPONENTSA uc;
    char host[256], path[DL_MAX_URL], extra[DL_MAX_URL], headers[2200];
    DWORD flags = INTERNET_FLAG_RELOAD | INTERNET_FLAG_NO_CACHE_WRITE | INTERNET_FLAG_NO_UI |
                  INTERNET_FLAG_KEEP_CONNECTION;
    static const char *accept[] = {"*/*", NULL};
    int attempt;

    *conn = NULL;
    *req = NULL;
    memset(&uc, 0, sizeof uc);
    uc.dwStructSize = sizeof uc;
    uc.lpszHostName = host;
    uc.dwHostNameLength = sizeof host;
    uc.lpszUrlPath = path;
    uc.dwUrlPathLength = sizeof path;
    uc.lpszExtraInfo = extra;
    uc.dwExtraInfoLength = sizeof extra;
    if (!wi.crack(url, 0, 0, &uc))
        return GetLastError();
    if (uc.nScheme != INTERNET_SCHEME_HTTP && uc.nScheme != INTERNET_SCHEME_HTTPS) {
        /* FTP and other schemes: no ranges. */
        *req = wi.open_url(session, url, NULL, 0, flags | INTERNET_FLAG_PASSIVE, 0);
        return *req != NULL ? 0 : GetLastError();
    }
    if (uc.nScheme == INTERNET_SCHEME_HTTPS)
        flags |= INTERNET_FLAG_SECURE;
    if (o->insecure)
        flags |= INTERNET_FLAG_IGNORE_CERT_CN_INVALID | INTERNET_FLAG_IGNORE_CERT_DATE_INVALID;
    headers[0] = '\0';
    if (to > from || from > 0) {
        char a[24], b[24];
        dl_u64(from, a);
        b[0] = '\0';
        if (to > from)
            dl_u64(to - 1, b);
        wsprintfA(headers, "Range: bytes=%s-%s\r\n", a, b);
    }
    if (lstrlenA(headers) + lstrlenA(o->headers) < (int)sizeof headers)
        lstrcatA(headers, o->headers);
    lstrcatA(path, extra);
    *conn = wi.connect(session, host, uc.nPort, NULL, NULL, INTERNET_SERVICE_HTTP, 0, 0);
    if (*conn == NULL)
        return GetLastError();
    *req = wi.request(*conn, "GET", path, NULL, NULL, accept, flags, 0);
    if (*req == NULL) {
        DWORD err = GetLastError();
        wi.close(*conn);
        *conn = NULL;
        return err;
    }
    for (attempt = 0; attempt < 2; attempt++) {
        DWORD err;
        if (wi.send(*req, headers[0] != '\0' ? headers : NULL, (DWORD)-1L, NULL, 0))
            return 0;
        err = GetLastError();
        /* With --no-check-certificate, accept an unknown CA and send again. */
        if (attempt == 0 && o->insecure &&
            (err == ERROR_INTERNET_INVALID_CA || err == ERROR_INTERNET_SEC_CERT_CN_INVALID ||
             err == ERROR_INTERNET_SEC_CERT_DATE_INVALID)) {
            DWORD sec = 0, len = sizeof sec;
            wi.query_option(*req, INTERNET_OPTION_SECURITY_FLAGS, &sec, &len);
            sec |= SECURITY_FLAG_IGNORE_UNKNOWN_CA | SECURITY_FLAG_IGNORE_CERT_CN_INVALID |
                   SECURITY_FLAG_IGNORE_CERT_DATE_INVALID | SECURITY_FLAG_IGNORE_REVOCATION;
            wi.set_option(*req, INTERNET_OPTION_SECURITY_FLAGS, &sec, sizeof sec);
            continue;
        }
        wi.close(*req);
        wi.close(*conn);
        *req = NULL;
        *conn = NULL;
        return err;
    }
    return ERROR_INTERNET_INVALID_CA;
}

/*
 * Closes the handles from dl_request.
 */
static void dl_close(HINTERNET conn, HINTERNET req)
{
    if (req != NULL)
        wi.close(req);
    if (conn != NULL)
        wi.close(conn);
}

/*
 * Writes n bytes at offset of the output file. Returns FALSE on a
 * write error.
 */
static BOOL dl_write_at(struct dl_file *f, ULONGLONG offset, const void *data, DWORD n)
{
    LONG high = (LONG)(offset >> 32);
    DWORD put = 0;
    BOOL ok;

    EnterCriticalSection(&f->lock);
    ok = SetFilePointer(f->h, (LONG)(DWORD)offset, &high, FILE_BEGIN) != INVALID_SET_FILE_POINTER ||
         GetLastError() == NO_ERROR;
    ok = ok && WriteFile(f->h, data, n, &put, NULL) && put == n;
    if (ok)
        f->done += n;
    LeaveCriticalSection(&f->lock);
    return ok;
}

/*
 * Thread of one segment: gets the range [from, to) and writes it, with
 * retries. Sets f->failed on an error.
 */
static DWORD WINAPI dl_segment_thread(LPVOID param)
{
    struct dl_segment *s = (struct dl_segment *)param;
    struct dl_file *f = s->f;
    BYTE *buf = (BYTE *)nb_alloc(DL_BUF);
    ULONGLONG pos = s->from;
    unsigned long tries = 0;

    if (buf == NULL) {
        f->error = 3;
        InterlockedExchange(&f->failed, 1);
        return 0;
    }
    while (pos < s->to && !f->failed) {
        HINTERNET conn = s->conn, req = s->req;
        DWORD got;
        s->conn = s->req = NULL;
        if (req == NULL) {
            if (dl_request(f->o, f->session, f->url, pos, s->to, &conn, &req) != 0 ||
                dl_status(req) != 206) {
                dl_close(conn, req);
                if (++tries >= f->o->tries) {
                    f->error = 4;
                    InterlockedExchange(&f->failed, 1);
                    break;
                }
                Sleep(1000);
                continue;
            }
        }
        for (;;) {
            DWORD want = s->to - pos < DL_BUF ? (DWORD)(s->to - pos) : DL_BUF;
            if (want == 0 || f->failed || !wi.read(req, buf, want, &got) || got == 0)
                break;
            if (!dl_write_at(f, pos, buf, got)) {
                f->error = 3;
                InterlockedExchange(&f->failed, 1);
                break;
            }
            pos += got;
        }
        dl_close(conn, req);
        if (pos < s->to && ++tries >= f->o->tries) {
            f->error = 4;
            InterlockedExchange(&f->failed, 1);
        }
    }
    nb_free(buf);
    return 0;
}

/*
 * Writes the progress line of a file to standard error.
 */
static void dl_progress(const char *name, ULONGLONG done, ULONGLONG size, DWORD start, BOOL end)
{
    char d[24], t[24], r[24], line[200];
    DWORD ms = GetTickCount() - start;
    ULONGLONG rate = ms > 0 ? done * 1000 / ms : 0;

    dl_bytes(done, d);
    dl_bytes(rate, r);
    if (size > 0) {
        dl_bytes(size, t);
        _snprintf(line, sizeof line, "\r%-24.24s %3u%% %10s/%-10s %10s/s  ETA %lus   ", name,
                  (unsigned)(done * 100 / size), d, t, r,
                  rate > 0 ? (unsigned long)((size - done) / rate) : 0UL);
    } else {
        _snprintf(line, sizeof line, "\r%-24.24s      %10s %10s/s   ", name, d, r);
    }
    line[sizeof line - 1] = '\0';
    fputs(line, stderr);
    if (end)
        fputs("\n", stderr);
}

/*
 * Decodes %XX escapes of a URL part in place.
 */
static void dl_unescape(char *s)
{
    char *o = s;

    for (; *s != '\0'; s++) {
        int hi, lo;
        if (s[0] == '%' && (hi = dl_hex_digit(s[1])) >= 0 && (lo = dl_hex_digit(s[2])) >= 0) {
            *o++ = (char)(hi * 16 + lo);
            s += 2;
        } else {
            *o++ = *s;
        }
    }
    *o = '\0';
}

/*
 * Makes the output file name from the URL: its last path part, without
 * the query. Gives "index.html" for an empty name.
 */
static void dl_name_from_url(const char *url, char *out, size_t size)
{
    char tmp[DL_MAX_URL];
    char *q, *slash, *p;

    lstrcpynA(tmp, url, sizeof tmp);
    q = strpbrk(tmp, "?#");
    if (q != NULL)
        *q = '\0';
    p = strstr(tmp, "://");
    p = p != NULL ? p + 3 : tmp;
    slash = strrchr(p, '/');
    p = slash != NULL ? slash + 1 : (char *)"";
    dl_unescape(p);
    lstrcpynA(out, *p != '\0' ? p : "index.html", (int)size);
    /* Remove characters that Windows does not allow in a name. */
    for (p = out; *p != '\0'; p++)
        if (strchr("\\/:*?\"<>|", *p) != NULL || (unsigned char)*p < 32)
            *p = '_';
}

/*
 * Gets the file name from a Content-Disposition header. Returns FALSE
 * if the header has no file name.
 */
static BOOL dl_name_from_disposition(HINTERNET req, char *out, size_t size)
{
    char h[512], *p, *e;

    if (!dl_header(req, HTTP_QUERY_CONTENT_DISPOSITION, h, sizeof h))
        return FALSE;
    p = strstr(h, "filename=");
    if (p == NULL)
        return FALSE;
    p += 9;
    if (*p == '"') {
        p++;
        e = strchr(p, '"');
    } else {
        e = strpbrk(p, "; ");
    }
    if (e != NULL)
        *e = '\0';
    /* Only the last path part: a server must not choose the folder. */
    for (e = p; *e != '\0'; e++)
        if (*e == '/' || *e == '\\')
            p = e + 1;
    if (*p == '\0' || strcmp(p, ".") == 0 || strcmp(p, "..") == 0)
        return FALSE;
    lstrcpynA(out, p, (int)size);
    for (p = out; *p != '\0'; p++)
        if (strchr(":*?\"<>|", *p) != NULL || (unsigned char)*p < 32)
            *p = '_';
    return TRUE;
}

/*
 * Makes the output path from the folder and the name. Without resume
 * and without a given name, adds ".1", ".2" and so on if the file
 * exists.
 */
static void dl_make_path(const struct dl_opts *o, const char *name, BOOL given, char *out)
{
    char base[MAX_PATH];
    int n;

    if (o->dir != NULL && o->dir[0] != '\0' && !(given && (name[0] == '\\' || name[1] == ':')))
        _snprintf(base, sizeof base, "%s\\%s", o->dir, name);
    else
        lstrcpynA(base, name, sizeof base);
    base[sizeof base - 1] = '\0';
    lstrcpynA(out, base, MAX_PATH);
    if (given || o->resume)
        return;
    for (n = 1; GetFileAttributesA(out) != INVALID_FILE_ATTRIBUTES && n < 10000; n++) {
        _snprintf(out, MAX_PATH, "%s.%d", base, n);
        out[MAX_PATH - 1] = '\0';
    }
}

/*
 * Compares the digest of a file with the expected checksum. Returns 0
 * if they agree, 1 if not, or 3 if a read of the file fails.
 */
static int dl_verify(const struct dl_opts *o, const char *path)
{
    struct nb_hash hs;
    struct nb_digest d;
    char hex[72];
    BYTE *buf = (BYTE *)nb_alloc(DL_BUF);
    HANDLE h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    DWORD got;

    if (h == INVALID_HANDLE_VALUE || buf == NULL) {
        if (h != INVALID_HANDLE_VALUE)
            CloseHandle(h);
        nb_free(buf);
        return 3;
    }
    nb_hash_init(&hs);
    while (ReadFile(h, buf, DL_BUF, &got, NULL) && got > 0)
        nb_hash_update(&hs, buf, got);
    CloseHandle(h);
    nb_free(buf);
    nb_hash_final(&hs, &d);
    if (lstrcmpiA(o->sum_type, "md5") == 0)
        nb_hex(d.md5, sizeof d.md5, hex);
    else if (lstrcmpiA(o->sum_type, "sha-1") == 0)
        nb_hex(d.sha1, sizeof d.sha1, hex);
    else
        nb_hex(d.sha256, sizeof d.sha256, hex);
    return lstrcmpiA(hex, o->sum_hex) == 0 ? 0 : 1;
}

/*
 * Gets the rest of a file through several connections. req is the open
 * first request, which becomes the first segment. Returns the exit
 * code.
 */
static int dl_parallel(const struct dl_opts *o, HINTERNET session, struct dl_task *t,
                       HANDLE h, HINTERNET conn, HINTERNET req, const char *name, DWORD start)
{
    struct dl_file f;
    struct dl_segment seg[DL_MAX_CONNS];
    HANDLE threads[DL_MAX_CONNS];
    unsigned long n = o->conns, i;
    ULONGLONG part;
    int running;

    if (t->size / n < DL_MIN_SEGMENT)
        n = (unsigned long)(t->size / DL_MIN_SEGMENT);
    if (n < 1)
        n = 1;
    part = t->size / n;
    memset(&f, 0, sizeof f);
    f.o = o;
    f.session = session;
    f.url = t->url;
    f.h = h;
    InitializeCriticalSection(&f.lock);
    /* Give the file its full size first, so that each segment can write
       at its offset. */
    {
        LONG high = (LONG)(t->size >> 32);
        SetFilePointer(h, (LONG)(DWORD)t->size, &high, FILE_BEGIN);
        SetEndOfFile(h);
    }
    for (i = 0; i < n; i++) {
        memset(&seg[i], 0, sizeof seg[i]);
        seg[i].f = &f;
        seg[i].from = part * i;
        seg[i].to = i + 1 == n ? t->size : part * (i + 1);
    }
    seg[0].conn = conn;
    seg[0].req = req;
    for (i = 0; i < n; i++) {
        DWORD id;
        threads[i] = CreateThread(NULL, 0, dl_segment_thread, &seg[i], 0, &id);
        if (threads[i] == NULL) {
            /* Without a thread, the segment runs here. */
            dl_segment_thread(&seg[i]);
        }
    }
    do {
        running = 0;
        for (i = 0; i < n; i++)
            if (threads[i] != NULL && WaitForSingleObject(threads[i], 0) == WAIT_TIMEOUT)
                running++;
        if (running > 0)
            Sleep(250);
        if (!o->quiet && o->jobs == 1) {
            ULONGLONG done;
            EnterCriticalSection(&f.lock);
            done = f.done;
            LeaveCriticalSection(&f.lock);
            dl_progress(name, done, t->size, start, running == 0);
        }
    } while (running > 0);
    for (i = 0; i < n; i++)
        if (threads[i] != NULL)
            CloseHandle(threads[i]);
    DeleteCriticalSection(&f.lock);
    return f.failed ? f.error : 0;
}

/*
 * Gets one file, with retries. Returns the exit code.
 */
static int dl_one(const struct dl_opts *o, HINTERNET session, struct dl_task *t)
{
    char name[MAX_PATH];
    DWORD start = GetTickCount();
    unsigned long attempt;
    int rc = 4;

    for (attempt = 0; attempt < o->tries; attempt++) {
        HINTERNET conn, req;
        ULONGLONG have = 0, length = 0;
        DWORD err, status;
        BOOL ranges, partial;
        HANDLE h;
        if (attempt > 0)
            Sleep(1000);
        /* With resume, find the size of the partial file first. */
        if (o->resume && t->path[0] != '\0') {
            WIN32_FILE_ATTRIBUTE_DATA fa;
            if (GetFileAttributesExA(t->path, GetFileExInfoStandard, &fa))
                have = ((ULONGLONG)fa.nFileSizeHigh << 32) | fa.nFileSizeLow;
        }
        err = dl_request(o, session, t->url, have, 0, &conn, &req);
        if (err != 0) {
            dl_error(o, t->url, err);
            rc = 4;
            continue;
        }
        status = dl_status(req);
        if (status == 416 && have > 0) {
            /* The partial file is already complete. */
            dl_close(conn, req);
            t->size = have;
            rc = 0;
            break;
        }
        if (status >= 400) {
            fprintf(stderr, "%s: %s: the server answers %lu\n",
                    o->style == NB_DL_ARIA2 ? "aria2c" : "wget", t->url, status);
            dl_close(conn, req);
            rc = 8;
            if (status < 500)
                break; /* A client error does not change with a retry. */
            continue;
        }
        partial = status == 206;
        ranges = partial;
        if (!partial && dl_header(req, HTTP_QUERY_ACCEPT_RANGES, name, sizeof name))
            ranges = lstrcmpiA(name, "bytes") == 0;
        dl_header_u64(req, HTTP_QUERY_CONTENT_LENGTH, &length);
        if (t->path[0] == '\0') {
            BOOL given = t->out != NULL;
            if (given)
                lstrcpynA(name, t->out, sizeof name);
            else if (!(o->disposition && dl_name_from_disposition(req, name, sizeof name)))
                dl_name_from_url(t->url, name, sizeof name);
            dl_make_path(o, name, given, t->path);
            /* A resume needs the size of the file that now has a name. */
            if (o->resume && have == 0 && GetFileAttributesA(t->path) != INVALID_FILE_ATTRIBUTES) {
                dl_close(conn, req);
                attempt--;
                continue;
            }
        }
        {
            const char *slash = strrchr(t->path, '\\');
            lstrcpynA(name, slash != NULL ? slash + 1 : t->path, sizeof name);
        }
        if (!partial)
            have = 0;
        t->size = length > 0 ? have + length : 0;
        h = CreateFileA(t->path, GENERIC_WRITE, FILE_SHARE_READ, NULL,
                        have > 0 ? OPEN_ALWAYS : CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        if (h == INVALID_HANDLE_VALUE) {
            nb_win_error(o->style == NB_DL_ARIA2 ? "aria2c" : "wget", t->path, GetLastError());
            dl_close(conn, req);
            rc = 3;
            break;
        }
        if (!o->quiet && o->jobs == 1)
            fprintf(stderr, "Saving to: %s%s\n", t->path, have > 0 ? " (continued)" : "");
        if (o->conns > 1 && have == 0 && ranges && t->size >= 2 * DL_MIN_SEGMENT) {
            rc = dl_parallel(o, session, t, h, conn, req, name, start);
            CloseHandle(h);
            if (rc == 0)
                break;
            continue;
        }
        {
            BYTE *buf = (BYTE *)nb_alloc(DL_BUF);
            ULONGLONG done = have;
            DWORD got, put, last = 0;
            LONG high = (LONG)(have >> 32);
            BOOL ok = buf != NULL;
            SetFilePointer(h, (LONG)(DWORD)have, &high, FILE_BEGIN);
            SetEndOfFile(h);
            while (ok && wi.read(req, buf, DL_BUF, &got) && got > 0) {
                if (!WriteFile(h, buf, got, &put, NULL) || put != got) {
                    ok = FALSE;
                    rc = 3;
                    break;
                }
                done += got;
                if (!o->quiet && o->jobs == 1 && GetTickCount() - last >= 500) {
                    last = GetTickCount();
                    dl_progress(name, done, t->size, start, FALSE);
                }
            }
            nb_free(buf);
            CloseHandle(h);
            dl_close(conn, req);
            if (!o->quiet && o->jobs == 1)
                dl_progress(name, done, t->size, start, TRUE);
            if (ok && (t->size == 0 || done == t->size)) {
                t->size = done;
                rc = 0;
                break;
            }
            if (rc != 3)
                rc = 4;
            if (rc == 3)
                break;
        }
    }
    t->ms = GetTickCount() - start;
    if (rc == 0 && o->sum_type[0] != '\0') {
        rc = dl_verify(o, t->path);
        if (rc == 1)
            fprintf(stderr, "%s: %s: the %s checksum does not agree\n",
                    o->style == NB_DL_ARIA2 ? "aria2c" : "wget", t->path, o->sum_type);
    }
    return rc;
}

/* The state of the job threads for many files. */
static struct {
    const struct dl_opts *o;
    HINTERNET session;
    struct dl_task *tasks;
    int count;
    int next;
    CRITICAL_SECTION lock; /* Guards next. Windows 95 InterlockedIncrement gives no value. */
} dl_jobs;

/*
 * Job thread: gets the next file of the list until no file is left.
 */
static DWORD WINAPI dl_job_thread(LPVOID unused)
{
    (void)unused;
    for (;;) {
        struct dl_task *t;
        int i;
        EnterCriticalSection(&dl_jobs.lock);
        i = dl_jobs.next++;
        LeaveCriticalSection(&dl_jobs.lock);
        if (i >= dl_jobs.count)
            return 0;
        t = &dl_jobs.tasks[i];
        t->result = dl_one(dl_jobs.o, dl_jobs.session, t);
        if (!dl_jobs.o->quiet && dl_jobs.o->jobs > 1)
            fprintf(stderr, "[%s] %s\n", t->result == 0 ? "OK" : "ERR",
                    t->path[0] != '\0' ? t->path : t->url);
    }
}

/*
 * Adds a URL to the task list. Returns FALSE if there is not
 * sufficient memory.
 */
static BOOL dl_add(struct dl_task **tasks, int *count, int *cap, const char *url, const char *out)
{
    struct dl_task *t;

    if (*count == *cap) {
        int c = *cap ? *cap * 2 : 16;
        void *p = nb_realloc(*tasks, c * sizeof **tasks);
        if (p == NULL)
            return FALSE;
        *tasks = (struct dl_task *)p;
        *cap = c;
    }
    t = &(*tasks)[(*count)++];
    memset(t, 0, sizeof *t);
    lstrcpynA(t->url, url, sizeof t->url);
    t->out = out;
    return TRUE;
}

/*
 * Reads the URLs of an input file (one for each line; '#' starts a
 * comment) into the task list. Returns FALSE on an error.
 */
static BOOL dl_read_input(const char *path, struct dl_task **tasks, int *count, int *cap)
{
    FILE *f = strcmp(path, "-") == 0 ? stdin : fopen(path, "r");
    char line[DL_MAX_URL];
    BOOL ok = TRUE;

    if (f == NULL) {
        fprintf(stderr, "cannot read %s\n", path);
        return FALSE;
    }
    while (ok && fgets(line, sizeof line, f) != NULL) {
        char *p = line, *e;
        while (*p == ' ' || *p == '\t')
            p++;
        e = p + strcspn(p, "\r\n \t");
        *e = '\0';
        if (*p != '\0' && *p != '#')
            ok = dl_add(tasks, count, cap, p, NULL);
    }
    if (f != stdin)
        fclose(f);
    return ok;
}

/* The options of the two styles. */
enum dl_opt_id { O_OUT, O_DIR, O_INPUT, O_AGENT, O_HEADER, O_CONNS, O_JOBS, O_TRIES,
                 O_TIMEOUT, O_QUIET, O_CONTINUE, O_INSECURE, O_DISPOSITION, O_CHECKSUM,
                 O_SPLIT, O_NONE };

/* One option: its letter, its long name, if it has a value, and the
   styles that know it (1 wget, 2 aria2c). */
static const struct {
    char letter;
    const char *name;
    BOOL value;
    int styles;
    enum dl_opt_id id;
} dl_options[] = {
    {'O', "output-document", TRUE, 1, O_OUT},
    {'o', "out", TRUE, 2, O_OUT},
    {'P', "directory-prefix", TRUE, 1, O_DIR},
    {'d', "dir", TRUE, 2, O_DIR},
    {'i', "input-file", TRUE, 3, O_INPUT},
    {'U', "user-agent", TRUE, 3, O_AGENT},
    {0, "header", TRUE, 3, O_HEADER},
    {'x', "max-connection-per-server", TRUE, 2, O_CONNS},
    {'s', "split", TRUE, 2, O_SPLIT},
    {'j', "max-concurrent-downloads", TRUE, 2, O_JOBS},
    {'t', "tries", TRUE, 1, O_TRIES},
    {'m', "max-tries", TRUE, 2, O_TRIES},
    {'T', "timeout", TRUE, 3, O_TIMEOUT},
    {'q', "quiet", FALSE, 3, O_QUIET},
    {'c', "continue", FALSE, 3, O_CONTINUE},
    {0, "no-check-certificate", FALSE, 1, O_INSECURE},
    {0, "check-certificate=false", FALSE, 2, O_INSECURE},
    {0, "content-disposition", FALSE, 1, O_DISPOSITION},
    {0, "checksum", TRUE, 3, O_CHECKSUM},
};

/*
 * Applies one option with its value. Returns FALSE if the value is not
 * valid.
 */
static BOOL dl_apply(struct dl_opts *o, enum dl_opt_id id, const char *v)
{
    unsigned long n;

    switch (id) {
    case O_OUT: o->out = v; return TRUE;
    case O_DIR: o->dir = v; return TRUE;
    case O_INPUT: o->input = v; return TRUE;
    case O_AGENT: o->agent = v; return TRUE;
    case O_HEADER:
        if (strchr(v, ':') == NULL || lstrlenA(o->headers) + lstrlenA(v) + 3 >= (int)sizeof o->headers)
            return FALSE;
        lstrcatA(o->headers, v);
        lstrcatA(o->headers, "\r\n");
        return TRUE;
    case O_CONNS:
    case O_SPLIT:
        if (!nb_parse_ulong(v, &n) || n < 1 || n > DL_MAX_CONNS)
            return FALSE;
        /* aria2c uses the smaller of -x and -s; one value is enough here. */
        if (id == O_CONNS || n < o->conns)
            o->conns = n;
        return TRUE;
    case O_JOBS:
        if (!nb_parse_ulong(v, &n) || n < 1 || n > DL_MAX_JOBS)
            return FALSE;
        o->jobs = n;
        return TRUE;
    case O_TRIES:
        if (!nb_parse_ulong(v, &n) || n > 100)
            return FALSE;
        o->tries = n == 0 ? 100 : n;
        return TRUE;
    case O_TIMEOUT:
        return nb_parse_ulong(v, &o->timeout) && o->timeout <= 3600;
    case O_QUIET: o->quiet = TRUE; return TRUE;
    case O_CONTINUE: o->resume = TRUE; return TRUE;
    case O_INSECURE: o->insecure = TRUE; return TRUE;
    case O_DISPOSITION: o->disposition = TRUE; return TRUE;
    case O_CHECKSUM: {
        const char *eq = strchr(v, '=');
        int tl = eq != NULL ? (int)(eq - v) : 0, hl;
        if (eq == NULL || tl >= (int)sizeof o->sum_type)
            return FALSE;
        lstrcpynA(o->sum_type, v, tl + 1);
        hl = lstrlenA(eq + 1);
        if (!((lstrcmpiA(o->sum_type, "md5") == 0 && hl == 32) ||
              (lstrcmpiA(o->sum_type, "sha-1") == 0 && hl == 40) ||
              (lstrcmpiA(o->sum_type, "sha-256") == 0 && hl == 64)))
            return FALSE;
        lstrcpyA(o->sum_hex, eq + 1);
        return TRUE;
    }
    default:
        return FALSE;
    }
}

/*
 * Reads the command line into o and the URLs into the task list.
 * Returns FALSE if it is not valid.
 */
static BOOL dl_parse(struct dl_opts *o, int argc, char **argv, struct dl_task **tasks,
                     int *count, int *cap)
{
    int bit = o->style == NB_DL_ARIA2 ? 2 : 1, i;
    size_t k;

    for (i = 1; i < argc; i++) {
        const char *a = argv[i];
        BOOL found = FALSE;
        if (a[0] == '-' && a[1] == '-' && a[2] != '\0') {
            const char *eq = strchr(a + 2, '=');
            int nl = eq != NULL ? (int)(eq - a - 2) : lstrlenA(a + 2);
            for (k = 0; k < sizeof dl_options / sizeof dl_options[0] && !found; k++) {
                const char *v;
                if (!(dl_options[k].styles & bit))
                    continue;
                /* A flag option can also be written with its value, as
                   in --check-certificate=false. */
                if (!dl_options[k].value && lstrcmpA(a + 2, dl_options[k].name) == 0) {
                    found = TRUE;
                    dl_apply(o, dl_options[k].id, "");
                    continue;
                }
                if (!dl_options[k].value || lstrlenA(dl_options[k].name) != nl ||
                    strncmp(a + 2, dl_options[k].name, nl) != 0)
                    continue;
                found = TRUE;
                v = eq != NULL ? eq + 1 : (i + 1 < argc ? argv[++i] : NULL);
                if (v == NULL || !dl_apply(o, dl_options[k].id, v))
                    return FALSE;
            }
            if (!found)
                return FALSE;
        } else if (a[0] == '-' && a[1] != '\0') {
            const char *p;
            for (p = a + 1; *p != '\0'; p++) {
                found = FALSE;
                for (k = 0; k < sizeof dl_options / sizeof dl_options[0] && !found; k++) {
                    const char *v;
                    if (dl_options[k].letter != *p || !(dl_options[k].styles & bit))
                        continue;
                    found = TRUE;
                    if (!dl_options[k].value) {
                        dl_apply(o, dl_options[k].id, "");
                        continue;
                    }
                    /* The value follows the letter or is the next argument. */
                    v = p[1] != '\0' ? p + 1 : (i + 1 < argc ? argv[++i] : NULL);
                    if (v == NULL || !dl_apply(o, dl_options[k].id, v))
                        return FALSE;
                    p += lstrlenA(p) - 1;
                }
                if (!found)
                    return FALSE;
            }
        } else if (!dl_add(tasks, count, cap, a, NULL)) {
            return FALSE;
        }
    }
    if (o->input != NULL && !dl_read_input(o->input, tasks, count, cap))
        return FALSE;
    return *count > 0;
}

/*
 * Writes the usage text of a style to standard error.
 */
static void dl_usage(int style)
{
    if (style == NB_DL_ARIA2)
        fprintf(stderr,
                "Usage: aria2c [-x N] [-s N] [-j N] [-d dir] [-o name] [-c] [-i file] [-q]\n"
                "              [-m tries] [-T seconds] [-U agent] [--header=H]\n"
                "              [--checksum=TYPE=DIGEST] [--check-certificate=false] url...\n");
    else
        fprintf(stderr,
                "Usage: wget [-O file] [-P dir] [-c] [-i file] [-q] [-t tries] [-T seconds]\n"
                "            [-U agent] [--header=H] [--content-disposition]\n"
                "            [--checksum=TYPE=DIGEST] [--no-check-certificate] url...\n");
}

/*
 * Runs the downloader with the command line of an applet. style is
 * NB_DL_WGET or NB_DL_ARIA2. Returns the exit code: 0 for success, 1
 * for a checksum or other error, 2 for incorrect options, 3 for a file
 * error. 4 is a network error and 8 an error answer from the server.
 */
int nb_dl_main(int argc, char **argv, int style)
{
    struct dl_opts o;
    struct dl_task *tasks = NULL;
    int count = 0, cap = 0, i, rc = 0;
    HINTERNET session;

    memset(&o, 0, sizeof o);
    o.style = style;
    o.agent = style == NB_DL_ARIA2 ? "aria2/1.37 (neobox)" : "Wget/1.24 (neobox)";
    o.conns = 1;
    o.jobs = style == NB_DL_ARIA2 ? 5 : 1;
    o.tries = 5;
    o.disposition = style == NB_DL_ARIA2;
    if (!dl_parse(&o, argc, argv, &tasks, &count, &cap)) {
        dl_usage(style);
        nb_free(tasks);
        return 2;
    }
    if (o.out != NULL && count > 1 && style == NB_DL_ARIA2) {
        fprintf(stderr, "aria2c: -o needs one URL\n");
        nb_free(tasks);
        return 2;
    }
    for (i = 0; i < count; i++)
        tasks[i].out = o.out;
    if (!dl_load_api()) {
        fprintf(stderr, "%s: this Windows has no WinInet (install Internet Explorer 3 or later)\n",
                style == NB_DL_ARIA2 ? "aria2c" : "wget");
        nb_free(tasks);
        return 1;
    }
    session = wi.open(o.agent, INTERNET_OPEN_TYPE_PRECONFIG, NULL, NULL, 0);
    if (session == NULL) {
        nb_win_error(style == NB_DL_ARIA2 ? "aria2c" : "wget", "cannot start WinInet",
                     GetLastError());
        nb_free(tasks);
        return 1;
    }
    if (o.timeout > 0) {
        DWORD ms = o.timeout * 1000;
        wi.set_option(session, INTERNET_OPTION_CONNECT_TIMEOUT, &ms, sizeof ms);
        wi.set_option(session, INTERNET_OPTION_RECEIVE_TIMEOUT, &ms, sizeof ms);
    }
    if ((int)o.jobs > count)
        o.jobs = (unsigned long)count;
    /* The progress line is for one file at a time. */
    if (o.jobs <= 1) {
        o.jobs = 1;
        for (i = 0; i < count; i++)
            tasks[i].result = dl_one(&o, session, &tasks[i]);
    } else {
        HANDLE threads[DL_MAX_JOBS];
        unsigned long j;
        dl_jobs.o = &o;
        dl_jobs.session = session;
        dl_jobs.tasks = tasks;
        dl_jobs.count = count;
        dl_jobs.next = 0;
        InitializeCriticalSection(&dl_jobs.lock);
        for (j = 0; j < o.jobs; j++) {
            DWORD id;
            threads[j] = CreateThread(NULL, 0, dl_job_thread, NULL, 0, &id);
        }
        for (j = 0; j < o.jobs; j++) {
            if (threads[j] != NULL) {
                WaitForSingleObject(threads[j], INFINITE);
                CloseHandle(threads[j]);
            }
        }
        /* A thread that did not start leaves files: get them here. */
        dl_job_thread(NULL);
        DeleteCriticalSection(&dl_jobs.lock);
    }
    if (style == NB_DL_ARIA2 && !o.quiet) {
        printf("\nDownload Results:\nstat|avg speed  |path/URI\n====+===========+=======\n");
    }
    for (i = 0; i < count; i++) {
        if (style == NB_DL_ARIA2 && !o.quiet) {
            char speed[24];
            dl_bytes(tasks[i].ms > 0 ? tasks[i].size * 1000 / tasks[i].ms : tasks[i].size, speed);
            printf("%s |%9s/s|%s\n", tasks[i].result == 0 ? " OK" : "ERR", speed,
                   tasks[i].path[0] != '\0' ? tasks[i].path : tasks[i].url);
        } else if (!o.quiet && tasks[i].result == 0) {
            char size[24];
            dl_bytes(tasks[i].size, size);
            printf("'%s' saved [%s]\n", tasks[i].path, size);
        }
        if (tasks[i].result != 0 && rc == 0)
            rc = tasks[i].result;
    }
    wi.close(session);
    nb_free(tasks);
    return rc;
}
