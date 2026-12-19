/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * nbevt.cpp - Reads the classic event logs and makes message texts.
 */
#include "nbevt.h"

#include <stdio.h>
#include <string.h>

#include "nbutil.h"

typedef HANDLE(WINAPI *ev_open_fn)(LPCSTR, LPCSTR);
typedef BOOL(WINAPI *ev_read_fn)(HANDLE, DWORD, DWORD, LPVOID, DWORD, DWORD *, DWORD *);
typedef BOOL(WINAPI *ev_close_fn)(HANDLE);

/*
 * Returns TRUE if this Windows has event logs.
 */
BOOL nb_evt_available(void)
{
    return nb_nt_at_least(3, 10) && nb_proc("advapi32.dll", "ReadEventLogA") != NULL;
}

/*
 * Reads a log and calls fn for each record.
 */
DWORD nb_evt_walk(const char *machine, const char *log, BOOL forwards, ULONGLONG min_time,
                  nb_evt_fn fn, void *ctx)
{
    ev_open_fn open_log = (ev_open_fn)(void *)nb_proc("advapi32.dll", "OpenEventLogA");
    ev_read_fn read_log = (ev_read_fn)(void *)nb_proc("advapi32.dll", "ReadEventLogA");
    ev_close_fn close_log = (ev_close_fn)(void *)nb_proc("advapi32.dll", "CloseEventLog");
    DWORD size = 64 * 1024, got, needed, err = ERROR_SUCCESS;
    BYTE *buf;
    HANDLE h;
    BOOL done = FALSE;

    if (open_log == NULL || read_log == NULL || close_log == NULL || !nb_nt_at_least(3, 10))
        return ERROR_CALL_NOT_IMPLEMENTED;
    h = open_log(machine, log);
    if (h == NULL)
        return GetLastError();
    buf = (BYTE *)nb_alloc(size);
    if (buf == NULL) {
        close_log(h);
        return ERROR_NOT_ENOUGH_MEMORY;
    }
    while (!done) {
        BYTE *p;
        DWORD flags = EVENTLOG_SEQUENTIAL_READ |
                      (forwards ? EVENTLOG_FORWARDS_READ : EVENTLOG_BACKWARDS_READ);
        if (!read_log(h, flags, 0, buf, size, &got, &needed)) {
            err = GetLastError();
            if (err == ERROR_INSUFFICIENT_BUFFER) {
                BYTE *nbuf = (BYTE *)nb_realloc(buf, needed);
                if (nbuf == NULL)
                    break;
                buf = nbuf;
                size = needed;
                err = ERROR_SUCCESS;
                continue;
            }
            if (err == ERROR_HANDLE_EOF)
                err = ERROR_SUCCESS;
            break;
        }
        for (p = buf; p < buf + got; p += ((EVENTLOGRECORD *)p)->Length) {
            const EVENTLOGRECORD *r = (const EVENTLOGRECORD *)p;
            if (min_time != 0 && nb_evt_time(r) < min_time) {
                if (!forwards) {
                    done = TRUE;
                    break;
                }
                continue;
            }
            if (!fn(ctx, r)) {
                done = TRUE;
                break;
            }
        }
    }
    nb_free(buf);
    close_log(h);
    return err;
}

/*
 * Returns the time of a record, in 100 ns units since 1601.
 */
ULONGLONG nb_evt_time(const EVENTLOGRECORD *r)
{
    return ((ULONGLONG)r->TimeGenerated + 11644473600ULL) * 10000000ULL;
}

/*
 * Returns the source name of a record. It follows the fixed part.
 */
const char *nb_evt_source(const EVENTLOGRECORD *r)
{
    return (const char *)r + sizeof(EVENTLOGRECORD);
}

/*
 * Returns insertion string number index of a record.
 */
const char *nb_evt_string(const EVENTLOGRECORD *r, int index)
{
    const char *s = (const char *)r + r->StringOffset;
    int i;

    if (index < 0 || index >= (int)r->NumStrings)
        return "";
    for (i = 0; i < index; i++)
        s += strlen(s) + 1;
    return s;
}

/*
 * Returns the type name of an event and its filter letter.
 */
const char *nb_evt_type_name(WORD type, char *letter)
{
    switch (type) {
    case EVENTLOG_ERROR_TYPE: *letter = 'e'; return "ERROR";
    case EVENTLOG_WARNING_TYPE: *letter = 'w'; return "WARNING";
    case EVENTLOG_AUDIT_SUCCESS: *letter = 's'; return "AUDIT SUCCESS";
    case EVENTLOG_AUDIT_FAILURE: *letter = 'f'; return "AUDIT FAILURE";
    default: *letter = 'i'; return "INFORMATION";
    }
}

/*
 * Releases the message files in the cache.
 */
void nb_evt_cache_clear(struct nb_evt_cache *c)
{
    int i;

    for (i = 0; i < c->count; i++)
        FreeLibrary(c->modules[i]);
    c->count = 0;
    c->source[0] = '\0';
    c->log[0] = '\0';
}

/*
 * Loads the message files of an event source into the cache. The
 * registry key Services\EventLog\<log>\<source> names the files.
 */
static void ev_cache_load(struct nb_evt_cache *c, const char *log, const char *source)
{
    char key[512], files[2048];
    char *p, *next;

    if (_stricmp(c->source, source) == 0 && _stricmp(c->log, log) == 0)
        return;
    nb_evt_cache_clear(c);
    lstrcpynA(c->source, source, sizeof c->source);
    lstrcpynA(c->log, log, sizeof c->log);
    _snprintf(key, sizeof key, "SYSTEM\\CurrentControlSet\\Services\\EventLog\\%s\\%s", log,
              source);
    key[sizeof key - 1] = '\0';
    if (!nb_reg_string(HKEY_LOCAL_MACHINE, key, "EventMessageFile", files, sizeof files, 0))
        return;
    for (p = files; p != NULL && *p != '\0' && c->count < NB_EVT_MAX_MODULES; p = next) {
        HMODULE h;
        next = strchr(p, ';');
        if (next != NULL)
            *next++ = '\0';
        h = LoadLibraryExA(p, NULL, LOAD_LIBRARY_AS_DATAFILE);
        if (h != NULL)
            c->modules[c->count++] = h;
    }
}

/*
 * Appends n bytes of text to out. Stops at the end of out (size bytes).
 */
static void ev_append(char *out, size_t size, size_t *len, const char *text, size_t n)
{
    if (*len + 1 >= size)
        return;
    if (n > size - *len - 1)
        n = size - *len - 1;
    memcpy(out + *len, text, n);
    *len += n;
    out[*len] = '\0';
}

/*
 * Puts the insertion strings into a message text. "%1" becomes the
 * first string, and so on. The function removes a format part such as
 * "!s!".
 */
static void ev_substitute(const char *fmt, char **strings, WORD nstrings, char *out, size_t size)
{
    size_t len = 0;

    out[0] = '\0';
    while (*fmt != '\0') {
        if (fmt[0] == '%' && fmt[1] >= '1' && fmt[1] <= '9') {
            unsigned long n = 0;
            fmt++;
            while (*fmt >= '0' && *fmt <= '9')
                n = n * 10UL + (unsigned long)(*fmt++ - '0');
            if (*fmt == '!') {
                const char *e = strchr(fmt + 1, '!');
                if (e != NULL)
                    fmt = e + 1;
            }
            if (n >= 1 && n <= nstrings)
                ev_append(out, size, &len, strings[n - 1], strlen(strings[n - 1]));
        } else if (fmt[0] == '%' && (fmt[1] == 'n' || fmt[1] == 'r')) {
            ev_append(out, size, &len, "\n", 1);
            fmt += 2;
        } else if (fmt[0] == '%' && fmt[1] == 't') {
            ev_append(out, size, &len, "\t", 1);
            fmt += 2;
        } else if (fmt[0] == '%' && fmt[1] != '\0' && fmt[1] != '%') {
            ev_append(out, size, &len, fmt + 1, 1);
            fmt += 2;
        } else {
            ev_append(out, size, &len, fmt, 1);
            fmt++;
        }
    }
}

/*
 * Makes the message text of a record into out.
 */
void nb_evt_message(struct nb_evt_cache *c, const char *log, const EVENTLOGRECORD *r,
                    BOOL local, char *out, size_t size)
{
    char *strings[64];
    char fmt[8192];
    WORD n = r->NumStrings < 64 ? r->NumStrings : 64;
    const char *s = (const char *)r + r->StringOffset;
    WORD i;
    int m;

    for (i = 0; i < n; i++) {
        strings[i] = (char *)s;
        s += strlen(s) + 1;
    }
    if (local) {
        ev_cache_load(c, log, nb_evt_source(r));
        for (m = 0; m < c->count; m++) {
            if (FormatMessageA(FORMAT_MESSAGE_FROM_HMODULE | FORMAT_MESSAGE_IGNORE_INSERTS,
                               c->modules[m], r->EventID, 0, fmt, sizeof fmt, NULL) > 0) {
                ev_substitute(fmt, strings, n, out, size);
                return;
            }
        }
    }
    out[0] = '\0';
    for (i = 0; i < n; i++) {
        size_t len = strlen(out);
        _snprintf(out + len, size - len, "%s%s", i ? ", " : "", strings[i]);
        out[size - 1] = '\0';
    }
}
