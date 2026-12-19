/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * nbutil.cpp - Shared functions for the neobox applets.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "nbutil.h"

/*
 * Returns the address of the function fn in the DLL dll. Loads the DLL
 * if it is not loaded. Returns NULL if the DLL or the function is not
 * present.
 */
FARPROC nb_proc(const char *dll, const char *fn)
{
    HMODULE h = GetModuleHandleA(dll);

    if (h == NULL)
        h = LoadLibraryA(dll);
    if (h == NULL)
        return NULL;
    return GetProcAddress(h, fn);
}

/*
 * Returns the version data of Windows. The function gets the true
 * version on Windows 8.1 and later. It keeps the result after the
 * first call.
 *
 * Windows 8.1 and later report version 6.2 to a program without a
 * compatibility manifest. RtlGetVersion in ntdll.dll gives the true
 * version. Windows 9x does not have this function.
 */
const struct nb_os *nb_os_version(void)
{
    typedef LONG(WINAPI * rtl_ver_fn)(OSVERSIONINFOW *);
    static struct nb_os os;
    static BOOL done = FALSE;
    OSVERSIONINFOA vi;
    rtl_ver_fn rtl;

    if (done)
        return &os;
    done = TRUE;

    memset(&vi, 0, sizeof vi);
    vi.dwOSVersionInfoSize = sizeof vi;
    if (GetVersionExA(&vi)) {
        os.major = vi.dwMajorVersion;
        os.minor = vi.dwMinorVersion;
        os.build = vi.dwBuildNumber;
        os.platform = vi.dwPlatformId;
        lstrcpynA(os.csd, vi.szCSDVersion, sizeof os.csd);
    }
    /* On 9x, the high word of the build number has the version. */
    if (os.platform != VER_PLATFORM_WIN32_NT) {
        os.build &= 0xFFFF;
        return &os;
    }

    rtl = (rtl_ver_fn)(void *)GetProcAddress(GetModuleHandleA("ntdll.dll"),
                                             "RtlGetVersion");
    if (rtl != NULL) {
        OSVERSIONINFOW wvi;
        memset(&wvi, 0, sizeof wvi);
        wvi.dwOSVersionInfoSize = sizeof wvi;
        if (rtl(&wvi) == 0) {
            os.major = wvi.dwMajorVersion;
            os.minor = wvi.dwMinorVersion;
            os.build = wvi.dwBuildNumber;
        }
    }
    return &os;
}

/*
 * Returns TRUE if Windows is version major.minor or later of the NT
 * family. Returns FALSE on Windows 9x.
 */
BOOL nb_nt_at_least(DWORD major, DWORD minor)
{
    const struct nb_os *os = nb_os_version();

    if (os->platform != VER_PLATFORM_WIN32_NT)
        return FALSE;
    return os->major > major || (os->major == major && os->minor >= minor);
}

/*
 * Writes "applet: text" and the Windows message for the error code err
 * to standard error.
 */
void nb_win_error(const char *applet, const char *text, DWORD err)
{
    char msg[512];
    DWORD n;

    n = FormatMessageA(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
                       NULL, err, 0, msg, sizeof msg, NULL);
    /* Remove the line end that FormatMessage adds. */
    while (n > 0 && (msg[n - 1] == '\r' || msg[n - 1] == '\n' || msg[n - 1] == ' '))
        msg[--n] = '\0';
    if (n == 0)
        lstrcpyA(msg, "unknown error");
    fprintf(stderr, "%s: %s: %s (error %lu)\n", applet, text, msg,
            (unsigned long)err);
}

/*
 * Turns on a privilege, for example "SeDebugPrivilege", in the token of
 * this process. Returns TRUE if the privilege is on. On Windows 9x, the
 * function does nothing and returns TRUE.
 */
BOOL nb_enable_privilege(const char *name)
{
    typedef BOOL(WINAPI * opt_fn)(HANDLE, DWORD, PHANDLE);
    typedef BOOL(WINAPI * lpv_fn)(LPCSTR, LPCSTR, PLUID);
    typedef BOOL(WINAPI * atp_fn)(HANDLE, BOOL, PTOKEN_PRIVILEGES, DWORD,
                                  PTOKEN_PRIVILEGES, PDWORD);
    opt_fn open_token;
    lpv_fn lookup;
    atp_fn adjust;
    HANDLE token;
    TOKEN_PRIVILEGES tp;
    BOOL ok;

    if (!nb_nt_at_least(3, 10))
        return TRUE;
    open_token = (opt_fn)(void *)nb_proc("advapi32.dll", "OpenProcessToken");
    lookup = (lpv_fn)(void *)nb_proc("advapi32.dll", "LookupPrivilegeValueA");
    adjust = (atp_fn)(void *)nb_proc("advapi32.dll", "AdjustTokenPrivileges");
    if (open_token == NULL || lookup == NULL || adjust == NULL)
        return FALSE;
    if (!open_token(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &token))
        return FALSE;
    memset(&tp, 0, sizeof tp);
    tp.PrivilegeCount = 1;
    tp.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
    ok = lookup(NULL, name, &tp.Privileges[0].Luid) &&
         adjust(token, FALSE, &tp, sizeof tp, NULL, NULL) &&
         GetLastError() == ERROR_SUCCESS;
    CloseHandle(token);
    return ok;
}

/*
 * Reads a string value from the registry into buf. size is the size of
 * buf. sam adds flags to KEY_READ, for example KEY_WOW64_64KEY. Returns
 * TRUE if the value is present. Expands REG_EXPAND_SZ values.
 */
BOOL nb_reg_string(HKEY root, const char *subkey, const char *value,
                   char *buf, DWORD size, REGSAM sam)
{
    HKEY key;
    DWORD type = 0;
    DWORD len = size;
    LONG rc;

    if (size == 0)
        return FALSE;
    buf[0] = '\0';
    if (RegOpenKeyExA(root, subkey, 0, KEY_READ | sam, &key) != ERROR_SUCCESS)
        return FALSE;
    rc = RegQueryValueExA(key, value, NULL, &type, (BYTE *)buf, &len);
    RegCloseKey(key);
    if (rc != ERROR_SUCCESS || (type != REG_SZ && type != REG_EXPAND_SZ)) {
        buf[0] = '\0';
        return FALSE;
    }
    buf[size - 1] = '\0';
    if (len < size)
        buf[len] = '\0';
    if (type == REG_EXPAND_SZ) {
        char tmp[MAX_PATH * 2];
        DWORD n = ExpandEnvironmentStringsA(buf, tmp, sizeof tmp);
        if (n > 0 && n <= sizeof tmp)
            lstrcpynA(buf, tmp, (int)size);
    }
    return TRUE;
}

/*
 * Reads a DWORD value from the registry. Returns TRUE if the value is
 * present.
 */
BOOL nb_reg_dword(HKEY root, const char *subkey, const char *value,
                  DWORD *out, REGSAM sam)
{
    HKEY key;
    DWORD type = 0;
    DWORD len = sizeof *out;
    LONG rc;

    if (RegOpenKeyExA(root, subkey, 0, KEY_READ | sam, &key) != ERROR_SUCCESS)
        return FALSE;
    rc = RegQueryValueExA(key, value, NULL, &type, (BYTE *)out, &len);
    RegCloseKey(key);
    return rc == ERROR_SUCCESS && type == REG_DWORD;
}

/*
 * Converts a counted UTF-16 string into the ANSI code page. len is the
 * number of characters. The result in buf always ends with a NUL.
 */
void nb_wide_to_ansi(const WCHAR *src, int len, char *buf, int size)
{
    int n = 0;

    if (size <= 0)
        return;
    if (src != NULL && len > 0)
        n = WideCharToMultiByte(CP_ACP, 0, src, len, buf, size - 1, NULL, NULL);
    if (n < 0)
        n = 0;
    buf[n] = '\0';
}

/*
 * Returns the file name part of a path.
 */
const char *nb_base_name(const char *path)
{
    const char *start = path;

    for (; *path != '\0'; path++) {
        if (*path == '\\' || *path == '/' || *path == ':')
            start = path + 1;
    }
    return start;
}

/*
 * Converts a decimal number. Returns TRUE if the full text is a number.
 */
BOOL nb_parse_ulong(const char *text, unsigned long *out)
{
    unsigned long v = 0;

    if (text == NULL || *text == '\0')
        return FALSE;
    for (; *text != '\0'; text++) {
        if (*text < '0' || *text > '9')
            return FALSE;
        v = v * 10UL + (unsigned long)(*text - '0');
    }
    *out = v;
    return TRUE;
}

/*
 * Writes a time span in units of 100 ns as "h:mm:ss.mmm" into buf.
 * buf must have space for 32 characters.
 */
void nb_format_span(ULONGLONG t100ns, char *buf)
{
    ULONGLONG ms = t100ns / 10000ULL;
    unsigned long msec = (unsigned long)(ms % 1000ULL);
    ULONGLONG s = ms / 1000ULL;
    unsigned long sec = (unsigned long)(s % 60ULL);
    unsigned long min = (unsigned long)((s / 60ULL) % 60ULL);
    unsigned long hours = (unsigned long)(s / 3600ULL);

    sprintf(buf, "%lu:%02lu:%02lu.%03lu", hours, min, sec, msec);
}

/*
 * Writes a FILETIME (UTC) as local time "yyyy-mm-dd hh:mm:ss" into buf.
 * buf must have space for 32 characters.
 */
void nb_format_filetime(const FILETIME *ft, char *buf)
{
    FILETIME local;
    SYSTEMTIME st;

    if (!FileTimeToLocalFileTime(ft, &local) || !FileTimeToSystemTime(&local, &st)) {
        lstrcpyA(buf, "?");
        return;
    }
    sprintf(buf, "%04u-%02u-%02u %02u:%02u:%02u", st.wYear, st.wMonth, st.wDay,
            st.wHour, st.wMinute, st.wSecond);
}

/*
 * Returns the current system time in units of 100 ns since 1601.
 */
ULONGLONG nb_now(void)
{
    SYSTEMTIME st;
    FILETIME ft;

    /* GetSystemTimeAsFileTime is not in Windows 95 before OSR2. */
    GetSystemTime(&st);
    SystemTimeToFileTime(&st, &ft);
    return ((ULONGLONG)ft.dwHighDateTime << 32) | ft.dwLowDateTime;
}

/*
 * Returns the time since Windows started, in milliseconds.
 *
 * GetTickCount64 is in Vista and later. The function finds it at run
 * time. Without it, the value goes back to zero after 49.7 days.
 */
ULONGLONG nb_uptime_ms(void)
{
    typedef ULONGLONG(WINAPI * tick64_fn)(void);
    tick64_fn tick64 =
        (tick64_fn)(void *)GetProcAddress(GetModuleHandleA("kernel32.dll"),
                                          "GetTickCount64");

    return tick64 != NULL ? tick64() : (ULONGLONG)GetTickCount();
}

/*
 * Returns TRUE if the program is a 32-bit program on 64-bit Windows.
 */
BOOL nb_is_wow64(void)
{
    typedef BOOL(WINAPI * iw_fn)(HANDLE, PBOOL);
    iw_fn is_wow64 = (iw_fn)(void *)GetProcAddress(GetModuleHandleA("kernel32.dll"),
                                                   "IsWow64Process");
    BOOL wow = FALSE;

    if (is_wow64 == NULL || !is_wow64(GetCurrentProcess(), &wow))
        return FALSE;
    return wow;
}

/*
 * Returns TRUE if Windows is a 64-bit version.
 */
BOOL nb_is_64bit_os(void)
{
#ifdef _WIN64
    return TRUE;
#else
    return nb_is_wow64();
#endif
}

/*
 * Reads the next option from argv. Options start with "-" or "/".
 * spec lists the option letters. A letter with ":" after it takes an
 * argument. The function ignores "-nobanner" and "-accepteula".
 * Returns the option letter, '?' for an unknown option or a missing
 * argument, or -1 at the first argument that is not an option.
 * After -1, st->index is the index of that argument.
 */
int nb_getopt(int argc, char **argv, const char *spec, struct nb_getopt *st)
{
    const char *a;
    const char *s;
    char c;

    if (st->index == 0)
        st->index = 1;
    st->arg = NULL;

    for (;;) {
        if (st->index >= argc)
            return -1;
        a = argv[st->index];
        if (st->pos == 0) {
            if ((a[0] != '-' && a[0] != '/') || a[1] == '\0')
                return -1;
            /* "/dev/sda" and "/tmp/x" are Linux-style paths, not options. */
            if (a[0] == '/' && strchr(a + 1, '/') != NULL)
                return -1;
            if (strcmp(a, "--") == 0) {
                st->index++;
                return -1;
            }
            if (_stricmp(a + 1, "nobanner") == 0 || _stricmp(a + 1, "accepteula") == 0) {
                st->index++;
                continue;
            }
            st->pos = 1;
        }
        break;
    }

    c = a[st->pos++];
    s = strchr(spec, c);
    if (s == NULL || c == ':') {
        /* Try the other case of the letter. PsTools options ignore case. */
        char other = (c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a')
                     : (c >= 'a' && c <= 'z') ? (char)(c - 'a' + 'A') : c;
        s = (other != c) ? strchr(spec, other) : NULL;
        if (s == NULL) {
            if (a[st->pos] == '\0') {
                st->index++;
                st->pos = 0;
            }
            return '?';
        }
        c = other;
    }
    if (s[1] == ':') {
        if (a[st->pos] != '\0') {
            st->arg = a + st->pos;
        } else if (st->index + 1 < argc) {
            st->arg = argv[++st->index];
        } else {
            st->index++;
            st->pos = 0;
            return '?';
        }
        st->index++;
        st->pos = 0;
        return c;
    }
    if (a[st->pos] == '\0') {
        st->index++;
        st->pos = 0;
    }
    return c;
}

/*
 * Gets size bytes of memory, set to zero, from the process heap.
 * Returns NULL if there is not sufficient memory.
 */
void *nb_alloc(size_t size)
{
    return HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, size ? size : 1);
}

/*
 * Changes the size of memory from nb_alloc(). p can be NULL. Returns
 * NULL if there is not sufficient memory; p then stays valid.
 */
void *nb_realloc(void *p, size_t size)
{
    if (p == NULL)
        return nb_alloc(size);
    return HeapReAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, p, size ? size : 1);
}

/*
 * Releases memory from nb_alloc() or nb_realloc(). p can be NULL.
 */
void nb_free(void *p)
{
    if (p != NULL)
        HeapFree(GetProcessHeap(), 0, p);
}

/*
 * Writes the unsigned 64-bit number v as decimal text into buf. If
 * group is TRUE, a comma separates each group of three digits. buf
 * must have space for 32 characters. Returns buf.
 */
char *nb_format_u64(ULONGLONG v, char *buf, BOOL group)
{
    char tmp[32];
    int n = 0, i, o = 0;

    do {
        tmp[n++] = (char)('0' + (int)(v % 10ULL));
        v /= 10ULL;
    } while (v != 0ULL);
    for (i = n - 1; i >= 0; i--) {
        buf[o++] = tmp[i];
        if (group && i > 0 && i % 3 == 0)
            buf[o++] = ',';
    }
    buf[o] = '\0';
    return buf;
}

/*
 * Reads one string of the version resource of a file, for example
 * "CompanyName", into out (size bytes). Uses the first language of
 * the translation table, then U.S. English. Returns FALSE if the file
 * has no such string.
 */
BOOL nb_version_string(const char *path, const char *key, char *out, size_t size)
{
    typedef DWORD(WINAPI * size_fn)(LPCSTR, LPDWORD);
    typedef BOOL(WINAPI * info_fn)(LPCSTR, DWORD, DWORD, LPVOID);
    typedef BOOL(WINAPI * query_fn)(LPCVOID, LPCSTR, LPVOID *, PUINT);
    size_fn vsize = (size_fn)(void *)nb_proc("version.dll", "GetFileVersionInfoSizeA");
    info_fn vinfo = (info_fn)(void *)nb_proc("version.dll", "GetFileVersionInfoA");
    query_fn vquery = (query_fn)(void *)nb_proc("version.dll", "VerQueryValueA");
    DWORD dummy, len32, lang = 0x040904B0UL;
    WORD *trans;
    UINT len;
    char sub[128];
    char *value;
    void *data;
    BOOL ok = FALSE;

    if (size > 0)
        out[0] = '\0';
    if (vsize == NULL || vinfo == NULL || vquery == NULL || strlen(key) > 64)
        return FALSE;
    len32 = vsize(path, &dummy);
    if (len32 == 0 || (data = nb_alloc(len32)) == NULL)
        return FALSE;
    if (vinfo(path, 0, len32, data)) {
        if (vquery(data, "\\VarFileInfo\\Translation", (LPVOID *)&trans, &len) && len >= 4)
            lang = ((DWORD)trans[0] << 16) | trans[1];
        sprintf(sub, "\\StringFileInfo\\%08lX\\%s", (unsigned long)lang, key);
        ok = vquery(data, sub, (LPVOID *)&value, &len) && len > 0;
        if (!ok) {
            sprintf(sub, "\\StringFileInfo\\040904E4\\%s", key);
            ok = vquery(data, sub, (LPVOID *)&value, &len) && len > 0;
        }
        if (ok)
            lstrcpynA(out, value, (int)size);
    }
    nb_free(data);
    return ok;
}

/*
 * Reads the name (default value) and the in-process server path of a
 * COM class from HKEY_CLASSES_ROOT\CLSID\{...}. sam adds flags to
 * KEY_READ, for example KEY_WOW64_32KEY. Either output can be NULL.
 * Expands environment variables in the path. Returns TRUE if the class
 * key exists.
 */
BOOL nb_clsid_info(const char *clsid, char *name, size_t nsize, char *path, size_t psize,
                   REGSAM sam)
{
    char key[128];
    HKEY h;

    if (name != NULL && nsize > 0)
        name[0] = '\0';
    if (path != NULL && psize > 0)
        path[0] = '\0';
    if (strlen(clsid) > 80)
        return FALSE;
    sprintf(key, "CLSID\\%s", clsid);
    if (RegOpenKeyExA(HKEY_CLASSES_ROOT, key, 0, KEY_READ | sam, &h) != ERROR_SUCCESS)
        return FALSE;
    RegCloseKey(h);
    if (name != NULL)
        nb_reg_string(HKEY_CLASSES_ROOT, key, NULL, name, (DWORD)nsize, sam);
    if (path != NULL) {
        strcat(key, "\\InprocServer32");
        nb_reg_string(HKEY_CLASSES_ROOT, key, NULL, path, (DWORD)psize, sam);
    }
    return TRUE;
}

/*
 * Finds the program file in a command line, for example
 * "\"C:\\x\\a.exe\" -b" or "rundll32.exe x.dll,Entry". Expands
 * environment variables and looks in PATH if the name has no
 * directory. Writes the result into out (size bytes). Returns TRUE if
 * the file exists.
 */
BOOL nb_command_image(const char *command, char *out, size_t size)
{
    char exp[MAX_PATH * 2], file[MAX_PATH * 2];
    const char *p;
    char *part;
    size_t n;
    DWORD got;

    if (size > 0)
        out[0] = '\0';
    got = ExpandEnvironmentStringsA(command, exp, sizeof exp);
    if (got == 0 || got > sizeof exp)
        lstrcpynA(exp, command, sizeof exp);
    p = exp;
    while (*p == ' ' || *p == '\t')
        p++;
    if (*p == '"') {
        const char *end = strchr(p + 1, '"');
        n = end != NULL ? (size_t)(end - p - 1) : strlen(p + 1);
        p++;
    } else {
        /* The longest prefix that ends with a space and names a file. */
        const char *sp = p;
        n = strlen(p);
        for (;;) {
            sp = strchr(sp, ' ');
            if (sp == NULL)
                break;
            memcpy(file, p, (size_t)(sp - p));
            file[sp - p] = '\0';
            if (GetFileAttributesA(file) != INVALID_FILE_ATTRIBUTES ||
                (strlen(file) > 4 && _stricmp(file + strlen(file) - 4, ".exe") == 0)) {
                n = (size_t)(sp - p);
                break;
            }
            sp++;
        }
    }
    if (n == 0 || n >= sizeof file)
        return FALSE;
    memcpy(file, p, n);
    file[n] = '\0';
    lstrcpynA(out, file, (int)size);
    if (GetFileAttributesA(file) != INVALID_FILE_ATTRIBUTES)
        return TRUE;
    if (strchr(file, '\\') == NULL && strchr(file, '/') == NULL) {
        char found[MAX_PATH];
        if (SearchPathA(NULL, file, strchr(file, '.') ? NULL : ".exe", sizeof found, found,
                        &part) > 0) {
            lstrcpynA(out, found, (int)size);
            return TRUE;
        }
    }
    return FALSE;
}

/*
 * Writes one CSV field to standard output (refer to nbutil.h).
 */
void nb_csv_field(const char *text, BOOL last)
{
    putchar('"');
    for (; text != NULL && *text != '\0'; text++) {
        if (*text == '"')
            putchar('"');
        putchar(*text);
    }
    putchar('"');
    putchar(last ? '\n' : ',');
}

/*
 * Returns TRUE if text contains pattern, without case (refer to
 * nbutil.h).
 */
BOOL nb_contains(const char *text, const char *pattern)
{
    const char *t, *p;

    for (; ; text++) {
        for (t = text, p = pattern; *p != '\0'; t++, p++) {
            char a = *t, b = *p;
            if (a >= 'A' && a <= 'Z')
                a = (char)(a + 32);
            if (b >= 'A' && b <= 'Z')
                b = (char)(b + 32);
            if (a != b)
                break;
        }
        if (*p == '\0')
            return TRUE;
        if (*text == '\0')
            return FALSE;
    }
}

/*
 * Writes "Type yes to continue: " to standard error and reads a line.
 * Returns TRUE if the line is "yes" (any case).
 */
BOOL nb_confirm_yes(void)
{
    char line[16];

    fprintf(stderr, "Type yes to continue: ");
    fflush(stderr);
    if (fgets(line, sizeof line, stdin) == NULL)
        return FALSE;
    line[strcspn(line, "\r\n")] = '\0';
    return lstrcmpiA(line, "yes") == 0;
}
