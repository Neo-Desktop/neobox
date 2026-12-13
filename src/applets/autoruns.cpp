/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * autoruns.cpp - The "autoruns" applet. Shows the programs, libraries
 * and drivers that start automatically with Windows or with a logon.
 *
 * The functions are the same as those of the console version of
 * Autoruns.
 *
 * Usage: autoruns [-a] [-m] [-c]
 *   -a  Also show the automatic services and the drivers (NT family).
 *   -m  Do not show entries whose file comes from Microsoft.
 *   -c  Write CSV.
 *
 * Locations: the Run, RunOnce and RunServices keys (also the 32-bit
 * view on 64-bit Windows and the policy keys), the Startup folders,
 * Winlogon (Shell, Userinit, Taskman), WIN.INI (load, run) and
 * SYSTEM.INI (shell) on Windows 9x, AppInit_DLLs, the Session Manager
 * BootExecute value, Image File Execution Options debuggers, the LSA
 * packages, Active Setup, Explorer browser helper objects, shell
 * execute hooks, delay-load shell service objects and scheduled tasks
 * (.job files and the Task Scheduler 2.0 store).
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbutil.h"

#ifndef KEY_WOW64_32KEY
#define KEY_WOW64_32KEY 0x0200
#endif
#ifndef KEY_WOW64_64KEY
#define KEY_WOW64_64KEY 0x0100
#endif

#define AR_CV "Software\\Microsoft\\Windows\\CurrentVersion"
#define AR_NTCV "Software\\Microsoft\\Windows NT\\CurrentVersion"

/* Options and state of the applet. */
struct ar_opts {
    BOOL services;           /* -a */
    BOOL hide_ms;            /* -m */
    BOOL csv;                /* -c */
    const char *location;    /* Current location. */
    BOOL header_done;        /* TRUE if the location header is written. */
    unsigned long count;     /* Entries shown. */
};

/*
 * Writes the usage text to standard error.
 */
static void ar_usage(void)
{
    fprintf(stderr, "Usage: autoruns [-a] [-m] [-c]\n"
                    "  -a  Also show the automatic services and the drivers.\n"
                    "  -m  Do not show entries whose file comes from Microsoft.\n"
                    "  -c  Write CSV.\n");
}

/*
 * Starts a new location. The applet writes its header before its first
 * entry.
 */
static void ar_location(struct ar_opts *o, const char *location)
{
    o->location = location;
    o->header_done = FALSE;
}

/*
 * Writes a CSV field: in quotes, with each quote doubled.
 */
static void ar_csv(const char *text, BOOL last)
{
    putchar('"');
    for (; *text != '\0'; text++) {
        if (*text == '"')
            putchar('"');
        putchar(*text);
    }
    putchar('"');
    putchar(last ? '\n' : ',');
}

/*
 * Writes one entry: its name, the command or value, and the file data.
 * If image is NULL, the applet finds the file in the command.
 */
static void ar_entry(struct ar_opts *o, const char *name, const char *command,
                     const char *image)
{
    char file[MAX_PATH * 2], company[128], description[256];
    BOOL exists;

    if (image != NULL) {
        DWORD n = ExpandEnvironmentStringsA(image, file, sizeof file);
        if (n == 0 || n > sizeof file)
            lstrcpynA(file, image, sizeof file);
        exists = GetFileAttributesA(file) != INVALID_FILE_ATTRIBUTES;
        if (!exists)
            exists = nb_command_image(file, file, sizeof file);
    } else {
        exists = nb_command_image(command, file, sizeof file);
    }
    company[0] = description[0] = '\0';
    if (exists) {
        nb_version_string(file, "CompanyName", company, sizeof company);
        nb_version_string(file, "FileDescription", description, sizeof description);
    }
    if (o->hide_ms && strstr(company, "Microsoft") != NULL)
        return;
    o->count++;
    if (o->csv) {
        ar_csv(o->location, FALSE);
        ar_csv(name, FALSE);
        ar_csv(command, FALSE);
        ar_csv(file, FALSE);
        ar_csv(exists ? "" : "File not found", FALSE);
        ar_csv(company, FALSE);
        ar_csv(description, TRUE);
        return;
    }
    if (!o->header_done) {
        printf("\n%s\n", o->location);
        o->header_done = TRUE;
    }
    printf("  %s\n", name);
    printf("    %s\n", command);
    if (!exists)
        printf("    File not found: %s\n", file[0] ? file : "(none)");
    else if (company[0] != '\0' || description[0] != '\0')
        printf("    %s%s%s\n", description, company[0] && description[0] ? " - " : "",
               company);
}

/*
 * Shows the string values of a registry key as entries.
 */
static void ar_values(struct ar_opts *o, HKEY root, const char *rootname,
                      const char *subkey, REGSAM sam)
{
    char location[512], name[256], data[2048];
    DWORD i, nlen, dlen, type;
    HKEY key;

    if (RegOpenKeyExA(root, subkey, 0, KEY_READ | sam, &key) != ERROR_SUCCESS)
        return;
    sprintf(location, "%s\\%s%s", rootname, subkey,
            (sam & KEY_WOW64_32KEY) ? " (32-bit)" : "");
    ar_location(o, location);
    for (i = 0;; i++) {
        nlen = sizeof name;
        dlen = sizeof data - 1;
        if (RegEnumValueA(key, i, name, &nlen, NULL, &type, (BYTE *)data, &dlen) !=
            ERROR_SUCCESS)
            break;
        if (type != REG_SZ && type != REG_EXPAND_SZ)
            continue;
        data[dlen] = '\0';
        if (data[0] == '\0')
            continue;
        ar_entry(o, name[0] ? name : "(Default)", data, NULL);
    }
    RegCloseKey(key);
}

/*
 * Shows one named string value of a registry key as an entry. If split
 * is TRUE, the value is a list (comma or space) and each item is an
 * entry.
 */
static void ar_value(struct ar_opts *o, HKEY root, const char *rootname,
                     const char *subkey, const char *value, BOOL split, REGSAM sam)
{
    char location[512], data[2048];
    char *p, *next;

    if (!nb_reg_string(root, subkey, value, data, sizeof data, sam) || data[0] == '\0')
        return;
    sprintf(location, "%s\\%s\\%s%s", rootname, subkey, value,
            (sam & KEY_WOW64_32KEY) ? " (32-bit)" : "");
    ar_location(o, location);
    if (!split) {
        ar_entry(o, value, data, NULL);
        return;
    }
    for (p = data; p != NULL && *p != '\0'; p = next) {
        while (*p == ' ' || *p == ',')
            p++;
        next = strpbrk(p, ", ");
        if (next != NULL)
            *next++ = '\0';
        if (*p != '\0')
            ar_entry(o, p, p, p);
    }
}

/*
 * Shows the strings of a REG_MULTI_SZ value as entries (for example
 * BootExecute or the LSA packages).
 */
static void ar_multi(struct ar_opts *o, const char *subkey, const char *value)
{
    char location[512];
    char data[4096];
    DWORD type, size = sizeof data - 2;
    HKEY key;
    char *p;

    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, subkey, 0, KEY_READ, &key) != ERROR_SUCCESS)
        return;
    memset(data, 0, sizeof data);
    if (RegQueryValueExA(key, value, NULL, &type, (BYTE *)data, &size) != ERROR_SUCCESS ||
        type != REG_MULTI_SZ) {
        RegCloseKey(key);
        return;
    }
    RegCloseKey(key);
    sprintf(location, "HKLM\\%s\\%s", subkey, value);
    ar_location(o, location);
    for (p = data; *p != '\0'; p += strlen(p) + 1) {
        char image[MAX_PATH];
        /* "autocheck autochk *" names autochk.exe; a package names a DLL. */
        if (_strnicmp(p, "autocheck ", 10) == 0) {
            const char *prog = p + 10;
            const char *sp = strchr(prog, ' ');
            size_t n = sp != NULL ? (size_t)(sp - prog) : strlen(prog);
            if (n >= MAX_PATH - 32)
                n = MAX_PATH - 32;
            sprintf(image, "%%SystemRoot%%\\System32\\%.*s.exe", (int)n, prog);
        } else if (strchr(p, '\\') == NULL && strchr(p, '.') == NULL) {
            sprintf(image, "%%SystemRoot%%\\System32\\%.200s.dll", p);
        } else {
            lstrcpynA(image, p, sizeof image);
        }
        if (strcmp(p, "\"\"") != 0)
            ar_entry(o, p, p, image);
    }
}

/*
 * Shows the subkeys of a key that name COM classes, for example the
 * browser helper objects, with the server path of each class.
 */
static void ar_clsid_subkeys(struct ar_opts *o, const char *subkey, REGSAM sam)
{
    char location[512], clsid[128], name[256], path[MAX_PATH];
    DWORD i, len;
    HKEY key;

    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, subkey, 0, KEY_READ | sam, &key) != ERROR_SUCCESS)
        return;
    sprintf(location, "HKLM\\%s%s", subkey, (sam & KEY_WOW64_32KEY) ? " (32-bit)" : "");
    ar_location(o, location);
    for (i = 0;; i++) {
        len = sizeof clsid;
        if (RegEnumKeyExA(key, i, clsid, &len, NULL, NULL, NULL, NULL) != ERROR_SUCCESS)
            break;
        nb_clsid_info(clsid, name, sizeof name, path, sizeof path, sam);
        ar_entry(o, name[0] ? name : clsid, clsid, path[0] ? path : clsid);
    }
    RegCloseKey(key);
}

/*
 * Shows the values of a key whose data or name is a COM class, for
 * example ShellServiceObjectDelayLoad or ShellExecuteHooks.
 */
static void ar_clsid_values(struct ar_opts *o, const char *subkey, BOOL clsid_in_name,
                            REGSAM sam)
{
    char location[512], vname[256], data[256], name[256], path[MAX_PATH];
    DWORD i, nlen, dlen, type;
    HKEY key;

    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, subkey, 0, KEY_READ | sam, &key) != ERROR_SUCCESS)
        return;
    sprintf(location, "HKLM\\%s%s", subkey, (sam & KEY_WOW64_32KEY) ? " (32-bit)" : "");
    ar_location(o, location);
    for (i = 0;; i++) {
        const char *clsid;
        nlen = sizeof vname;
        dlen = sizeof data - 1;
        if (RegEnumValueA(key, i, vname, &nlen, NULL, &type, (BYTE *)data, &dlen) !=
            ERROR_SUCCESS)
            break;
        data[type == REG_SZ ? dlen : 0] = '\0';
        clsid = clsid_in_name ? vname : data;
        if (clsid[0] != '{')
            continue;
        nb_clsid_info(clsid, name, sizeof name, path, sizeof path, sam);
        ar_entry(o, name[0] ? name : (vname[0] ? vname : clsid), clsid,
                 path[0] ? path : clsid);
    }
    RegCloseKey(key);
}

/*
 * Shows the files and shortcuts of a Startup folder. value names the
 * folder in the "Shell Folders" key, for example "Common Startup".
 */
static void ar_startup_folder(struct ar_opts *o, HKEY root, const char *value)
{
    char dir[MAX_PATH], pattern[MAX_PATH + 4], path[MAX_PATH * 2];
    WIN32_FIND_DATAA fd;
    HANDLE f;

    if (!nb_reg_string(root, AR_CV "\\Explorer\\Shell Folders", value, dir, sizeof dir, 0) ||
        dir[0] == '\0')
        return;
    ar_location(o, dir);
    sprintf(pattern, "%s\\*", dir);
    f = FindFirstFileA(pattern, &fd);
    if (f == INVALID_HANDLE_VALUE)
        return;
    do {
        if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ||
            _stricmp(fd.cFileName, "desktop.ini") == 0)
            continue;
        sprintf(path, "%s\\%s", dir, fd.cFileName);
        ar_entry(o, fd.cFileName, path, path);
    } while (FindNextFileA(f, &fd));
    FindClose(f);
}

/*
 * Shows the Image File Execution Options keys that have a Debugger
 * value: the debugger starts in place of the program.
 */
static void ar_ifeo(struct ar_opts *o, REGSAM sam)
{
    const char *base = AR_NTCV "\\Image File Execution Options";
    char location[512], sub[256], key_path[512], debugger[1024];
    DWORD i, len;
    HKEY key;

    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, base, 0, KEY_READ | sam, &key) != ERROR_SUCCESS)
        return;
    sprintf(location, "HKLM\\%s%s", base, (sam & KEY_WOW64_32KEY) ? " (32-bit)" : "");
    ar_location(o, location);
    for (i = 0;; i++) {
        len = sizeof sub;
        if (RegEnumKeyExA(key, i, sub, &len, NULL, NULL, NULL, NULL) != ERROR_SUCCESS)
            break;
        sprintf(key_path, "%s\\%s", base, sub);
        if (nb_reg_string(HKEY_LOCAL_MACHINE, key_path, "Debugger", debugger,
                          sizeof debugger, sam) &&
            debugger[0] != '\0')
            ar_entry(o, sub, debugger, NULL);
    }
    RegCloseKey(key);
}

/*
 * Shows Active Setup components with a StubPath: commands that run
 * one time for each new user at logon.
 */
static void ar_active_setup(struct ar_opts *o, REGSAM sam)
{
    const char *base = "Software\\Microsoft\\Active Setup\\Installed Components";
    char location[512], sub[256], key_path[512], stub[1024], name[256];
    DWORD i, len;
    HKEY key;

    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, base, 0, KEY_READ | sam, &key) != ERROR_SUCCESS)
        return;
    sprintf(location, "HKLM\\%s%s", base, (sam & KEY_WOW64_32KEY) ? " (32-bit)" : "");
    ar_location(o, location);
    for (i = 0;; i++) {
        len = sizeof sub;
        if (RegEnumKeyExA(key, i, sub, &len, NULL, NULL, NULL, NULL) != ERROR_SUCCESS)
            break;
        sprintf(key_path, "%s\\%s", base, sub);
        if (!nb_reg_string(HKEY_LOCAL_MACHINE, key_path, "StubPath", stub, sizeof stub,
                           sam) ||
            stub[0] == '\0')
            continue;
        if (!nb_reg_string(HKEY_LOCAL_MACHINE, key_path, NULL, name, sizeof name, sam) ||
            name[0] == '\0')
            lstrcpynA(name, sub, sizeof name);
        ar_entry(o, name, stub, NULL);
    }
    RegCloseKey(key);
}

/*
 * Shows the services that start automatically (kernel drivers,
 * file system drivers and Win32 services), from the service control
 * manager. NT family only.
 */
static void ar_services(struct ar_opts *o, BOOL drivers)
{
    typedef SC_HANDLE(WINAPI * open_scm_fn)(LPCSTR, LPCSTR, DWORD);
    typedef BOOL(WINAPI * enum_fn)(SC_HANDLE, DWORD, DWORD, LPENUM_SERVICE_STATUSA, DWORD,
                                   LPDWORD, LPDWORD, LPDWORD);
    typedef SC_HANDLE(WINAPI * open_svc_fn)(SC_HANDLE, LPCSTR, DWORD);
    typedef BOOL(WINAPI * query_fn)(SC_HANDLE, LPQUERY_SERVICE_CONFIGA, DWORD, LPDWORD);
    typedef BOOL(WINAPI * close_fn)(SC_HANDLE);
    open_scm_fn open_scm = (open_scm_fn)(void *)nb_proc("advapi32.dll", "OpenSCManagerA");
    enum_fn enum_svc = (enum_fn)(void *)nb_proc("advapi32.dll", "EnumServicesStatusA");
    open_svc_fn open_svc = (open_svc_fn)(void *)nb_proc("advapi32.dll", "OpenServiceA");
    query_fn query = (query_fn)(void *)nb_proc("advapi32.dll", "QueryServiceConfigA");
    close_fn close_svc = (close_fn)(void *)nb_proc("advapi32.dll", "CloseServiceHandle");
    ENUM_SERVICE_STATUSA *list;
    DWORD need = 0, count = 0, resume = 0, i;
    SC_HANDLE scm;

    if (open_scm == NULL || enum_svc == NULL || open_svc == NULL || query == NULL ||
        close_svc == NULL)
        return;
    scm = open_scm(NULL, NULL, SC_MANAGER_ENUMERATE_SERVICE | SC_MANAGER_CONNECT);
    if (scm == NULL)
        return;
    list = (ENUM_SERVICE_STATUSA *)nb_alloc(256 * 1024);
    if (list == NULL) {
        close_svc(scm);
        return;
    }
    ar_location(o, drivers ? "Drivers (HKLM\\System\\CurrentControlSet\\Services)"
                           : "Services (HKLM\\System\\CurrentControlSet\\Services)");
    if (enum_svc(scm, drivers ? SERVICE_DRIVER : SERVICE_WIN32, SERVICE_STATE_ALL, list,
                 256 * 1024, &need, &count, &resume)) {
        for (i = 0; i < count; i++) {
            BYTE cfgbuf[8192];
            QUERY_SERVICE_CONFIGA *cfg = (QUERY_SERVICE_CONFIGA *)(void *)cfgbuf;
            SC_HANDLE svc = open_svc(scm, list[i].lpServiceName, SERVICE_QUERY_CONFIG);
            if (svc == NULL)
                continue;
            if (query(svc, cfg, sizeof cfgbuf, &need) &&
                cfg->dwStartType <= SERVICE_AUTO_START && cfg->lpBinaryPathName != NULL &&
                cfg->lpBinaryPathName[0] != '\0') {
                char image[MAX_PATH * 2];
                const char *bin = cfg->lpBinaryPathName;
                /* Driver paths are often "\SystemRoot\..." or "System32\...". */
                if (_strnicmp(bin, "\\SystemRoot\\", 12) == 0)
                    sprintf(image, "%%SystemRoot%%\\%.400s", bin + 12);
                else if (_strnicmp(bin, "System32\\", 9) == 0)
                    sprintf(image, "%%SystemRoot%%\\%.400s", bin);
                else if (_strnicmp(bin, "\\??\\", 4) == 0)
                    lstrcpynA(image, bin + 4, sizeof image);
                else
                    image[0] = '\0';
                ar_entry(o, list[i].lpServiceName, bin, image[0] ? image : NULL);
            }
            close_svc(svc);
        }
    }
    nb_free(list);
    close_svc(scm);
}

/*
 * Shows the Run keys of one registry view (sam) of HKLM, and of HKCU
 * with the native view.
 */
static void ar_run_keys(struct ar_opts *o, REGSAM sam)
{
    static const char *const keys[] = {
        AR_CV "\\Run", AR_CV "\\RunOnce", AR_CV "\\RunOnceEx", AR_CV "\\RunServices",
        AR_CV "\\RunServicesOnce", AR_CV "\\Policies\\Explorer\\Run"};
    size_t i;

    for (i = 0; i < sizeof keys / sizeof keys[0]; i++)
        ar_values(o, HKEY_LOCAL_MACHINE, "HKLM", keys[i], sam);
    if (!(sam & KEY_WOW64_32KEY))
        for (i = 0; i < sizeof keys / sizeof keys[0]; i++)
            ar_values(o, HKEY_CURRENT_USER, "HKCU", keys[i], 0);
}

/*
 * Reads a whole file into memory, with a terminating zero byte. Returns
 * NULL if the applet cannot read the file or the file is larger than
 * limit bytes. The
 * caller releases the memory with nb_free().
 */
static char *ar_read_file(const char *path, DWORD limit, DWORD *size)
{
    HANDLE f = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                           OPEN_EXISTING, 0, NULL);
    DWORD n, got = 0;
    char *buf;

    if (f == INVALID_HANDLE_VALUE)
        return NULL;
    n = GetFileSize(f, NULL);
    if (n == INVALID_FILE_SIZE || n > limit) {
        CloseHandle(f);
        return NULL;
    }
    buf = (char *)nb_alloc(n + 2);
    if (buf != NULL && (!ReadFile(f, buf, n, &got, NULL) || got != n)) {
        nb_free(buf);
        buf = NULL;
    }
    CloseHandle(f);
    if (buf != NULL) {
        buf[n] = buf[n + 1] = '\0';
        *size = n;
    }
    return buf;
}

/*
 * Converts a task XML file to ANSI text. The file is UTF-16 (with a
 * byte order mark) or UTF-8. Returns NULL on error. The caller
 * releases the memory with nb_free().
 */
static char *ar_task_text(char *raw, DWORD size)
{
    WCHAR *wide = NULL;
    const WCHAR *src;
    int wlen, alen;
    char *text;

    if (size >= 2 && (unsigned char)raw[0] == 0xFF && (unsigned char)raw[1] == 0xFE) {
        src = (const WCHAR *)(raw + 2);
        wlen = (int)((size - 2) / 2);
    } else {
        const char *u = raw;
        int ulen = (int)size;
        if (size >= 3 && (unsigned char)raw[0] == 0xEF && (unsigned char)raw[1] == 0xBB &&
            (unsigned char)raw[2] == 0xBF) {
            u += 3;
            ulen -= 3;
        }
        wlen = MultiByteToWideChar(CP_UTF8, 0, u, ulen, NULL, 0);
        if (wlen <= 0)
            return NULL;
        wide = (WCHAR *)nb_alloc((size_t)wlen * sizeof(WCHAR));
        if (wide == NULL)
            return NULL;
        MultiByteToWideChar(CP_UTF8, 0, u, ulen, wide, wlen);
        src = wide;
    }
    alen = WideCharToMultiByte(CP_ACP, 0, src, wlen, NULL, 0, NULL, NULL);
    text = (char *)nb_alloc((size_t)alen + 1);
    if (text != NULL) {
        WideCharToMultiByte(CP_ACP, 0, src, wlen, text, alen, NULL, NULL);
        text[alen] = '\0';
    }
    nb_free(wide);
    return text;
}

/*
 * Finds the text of the next XML element tag (for example "Command")
 * at or after *pos and before end. Copies the text, with the XML
 * entities decoded, into out. Moves *pos after the element. Returns
 * FALSE if there is no such element.
 */
static BOOL ar_xml_value(const char **pos, const char *end, const char *tag, char *out,
                         size_t size)
{
    char open[64], close[64];
    const char *a, *b;
    size_t n = 0;

    sprintf(open, "<%s>", tag);
    sprintf(close, "</%s>", tag);
    a = strstr(*pos, open);
    if (a == NULL || (end != NULL && a >= end))
        return FALSE;
    a += strlen(open);
    b = strstr(a, close);
    if (b == NULL)
        return FALSE;
    *pos = b + strlen(close);
    while (a < b && n + 1 < size) {
        static const char *const ent[][2] = {{"&amp;", "&"}, {"&lt;", "<"}, {"&gt;", ">"},
                                             {"&quot;", "\""}, {"&apos;", "'"}};
        size_t k;
        for (k = 0; k < sizeof ent / sizeof ent[0]; k++) {
            size_t len = strlen(ent[k][0]);
            if (strncmp(a, ent[k][0], len) == 0) {
                out[n++] = ent[k][1][0];
                a += len;
                break;
            }
        }
        if (k == sizeof ent / sizeof ent[0])
            out[n++] = *a++;
    }
    out[n] = '\0';
    return TRUE;
}

/*
 * Shows the actions of one task XML file. name is the task name, for
 * example "\Microsoft\Windows\Defrag\ScheduledDefrag".
 */
static void ar_task_xml(struct ar_opts *o, const char *path, const char *name)
{
    DWORD size;
    char *raw = ar_read_file(path, 1024 * 1024, &size);
    char *text, label[MAX_PATH + 16];
    const char *pos, *settings;
    char value[16];

    if (raw == NULL)
        return;
    text = ar_task_text(raw, size);
    nb_free(raw);
    if (text == NULL)
        return;
    /* The <Enabled> value of <Settings>, not the one of a trigger. */
    lstrcpynA(label, name, MAX_PATH);
    settings = strstr(text, "<Settings>");
    if (settings != NULL) {
        pos = settings;
        if (ar_xml_value(&pos, strstr(settings, "</Settings>"), "Enabled", value,
                         sizeof value) &&
            _stricmp(value, "false") == 0)
            strcat(label, " (disabled)");
    }
    pos = text;
    for (;;) {
        const char *exec = strstr(pos, "<Exec>");
        const char *com = strstr(pos, "<ComHandler>");
        if (exec != NULL && (com == NULL || exec < com)) {
            char cmd[MAX_PATH * 2], args[MAX_PATH * 2], line[MAX_PATH * 4 + 4];
            const char *end = strstr(exec, "</Exec>");
            pos = exec;
            if (!ar_xml_value(&pos, end, "Command", cmd, sizeof cmd))
                cmd[0] = '\0';
            pos = exec;
            if (!ar_xml_value(&pos, end, "Arguments", args, sizeof args))
                args[0] = '\0';
            pos = end != NULL ? end : exec + 6;
            if (cmd[0] == '\0')
                continue;
            /* Quote the program if it has a space and no quotes. */
            if (strchr(cmd, ' ') != NULL && cmd[0] != '"')
                sprintf(line, "\"%s\"%s%s", cmd, args[0] ? " " : "", args);
            else
                sprintf(line, "%s%s%s", cmd, args[0] ? " " : "", args);
            ar_entry(o, label, line, NULL);
        } else if (com != NULL) {
            char clsid[64], cname[256], cpath[MAX_PATH];
            const char *end = strstr(com, "</ComHandler>");
            pos = com;
            if (!ar_xml_value(&pos, end, "ClassId", clsid, sizeof clsid))
                clsid[0] = '\0';
            pos = end != NULL ? end : com + 12;
            if (clsid[0] == '\0')
                continue;
            cpath[0] = '\0';
            nb_clsid_info(clsid, cname, sizeof cname, cpath, sizeof cpath, 0);
            ar_entry(o, label, clsid, cpath[0] ? cpath : clsid);
        } else {
            break;
        }
    }
    nb_free(text);
}

/*
 * Shows the tasks in a folder of the Task Scheduler 2.0 store and in
 * its subfolders. root is the store folder; rel is the task path below
 * it ("" for the root).
 */
static void ar_task_dir(struct ar_opts *o, const char *root, const char *rel, int depth)
{
    char pattern[MAX_PATH * 2], path[MAX_PATH * 2], name[MAX_PATH * 2];
    WIN32_FIND_DATAA fd;
    HANDLE f;

    if (depth > 16)
        return;
    sprintf(pattern, "%s%s\\*", root, rel);
    f = FindFirstFileA(pattern, &fd);
    if (f == INVALID_HANDLE_VALUE)
        return;
    do {
        if (strcmp(fd.cFileName, ".") == 0 || strcmp(fd.cFileName, "..") == 0)
            continue;
        if (strlen(rel) + strlen(fd.cFileName) + strlen(root) + 2 >= MAX_PATH)
            continue;
        sprintf(name, "%s\\%s", rel, fd.cFileName);
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            ar_task_dir(o, root, name, depth + 1);
            continue;
        }
        sprintf(path, "%s%s", root, name);
        ar_task_xml(o, path, name);
    } while (FindNextFileA(f, &fd));
    FindClose(f);
}

/*
 * Reads a UTF-16 string of a .job file at *off: a 16-bit count of
 * characters (with the terminating zero), then the characters. Writes
 * it as ANSI into out and moves *off after it. Returns FALSE if the
 * string is not in the file.
 */
static BOOL ar_job_string(const char *buf, DWORD size, DWORD *off, char *out, int outsize)
{
    WORD count;
    out[0] = '\0';
    if (*off + 2 > size)
        return FALSE;
    count = (WORD)((unsigned char)buf[*off] | ((unsigned char)buf[*off + 1] << 8));
    *off += 2;
    if (*off + (DWORD)count * 2 > size)
        return FALSE;
    if (count > 0) {
        int n = WideCharToMultiByte(CP_ACP, 0, (const WCHAR *)(buf + *off), count, out,
                                    outsize - 1, NULL, NULL);
        out[n > 0 ? n : 0] = '\0';
    }
    *off += (DWORD)count * 2;
    return TRUE;
}

/*
 * Shows the .job files of the Task Scheduler 1.0 folder (Windows 98,
 * ME, 2000, XP and 2003; later versions can also have them).
 */
static void ar_job_files(struct ar_opts *o)
{
    static char dir[MAX_PATH];
    char pattern[MAX_PATH + 8], path[MAX_PATH * 2];
    WIN32_FIND_DATAA fd;
    HANDLE f;
    UINT n = GetWindowsDirectoryA(dir, MAX_PATH - 8);

    if (n == 0 || n >= MAX_PATH - 8)
        return;
    strcat(dir, "\\Tasks");
    ar_location(o, dir);
    sprintf(pattern, "%s\\*.job", dir);
    f = FindFirstFileA(pattern, &fd);
    if (f == INVALID_HANDLE_VALUE)
        return;
    do {
        DWORD size, off, flags;
        char *buf;
        char app[MAX_PATH], params[MAX_PATH], line[MAX_PATH * 2 + 4], label[MAX_PATH + 16];

        sprintf(path, "%s\\%s", dir, fd.cFileName);
        buf = ar_read_file(path, 256 * 1024, &size);
        if (buf == NULL)
            continue;
        /* Fixed-length section: 68 bytes. Flags at 60, app name offset at 20. */
        if (size < 70) {
            nb_free(buf);
            continue;
        }
        off = (unsigned char)buf[20] | ((unsigned char)buf[21] << 8);
        flags = (DWORD)(unsigned char)buf[60] | ((DWORD)(unsigned char)buf[61] << 8) |
                ((DWORD)(unsigned char)buf[62] << 16) | ((DWORD)(unsigned char)buf[63] << 24);
        if (ar_job_string(buf, size, &off, app, sizeof app) && app[0] != '\0') {
            ar_job_string(buf, size, &off, params, sizeof params);
            if (strchr(app, ' ') != NULL && app[0] != '"')
                sprintf(line, "\"%s\"%s%s", app, params[0] ? " " : "", params);
            else
                sprintf(line, "%s%s%s", app, params[0] ? " " : "", params);
            lstrcpynA(label, fd.cFileName, MAX_PATH);
            if (flags & 0x4 /* TASK_FLAG_DISABLED */)
                strcat(label, " (disabled)");
            ar_entry(o, label, line, NULL);
        }
        nb_free(buf);
    } while (FindNextFileA(f, &fd));
    FindClose(f);
}

/*
 * Shows the scheduled tasks: the .job files and the Task Scheduler 2.0
 * store (Windows Vista and later).
 */
static void ar_scheduled_tasks(struct ar_opts *o)
{
    static char root[MAX_PATH];
    UINT n;
    DWORD attr;

    ar_job_files(o);
    n = GetWindowsDirectoryA(root, MAX_PATH - 24);
    if (n == 0 || n >= MAX_PATH - 24)
        return;
    /* A 32-bit process on 64-bit Windows sees System32 through Sysnative. */
    if (nb_is_wow64()) {
        strcat(root, "\\Sysnative\\Tasks");
        attr = GetFileAttributesA(root);
        if (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY)) {
            ar_location(o, root);
            ar_task_dir(o, root, "", 0);
            return;
        }
        root[n] = '\0';
    }
    strcat(root, "\\System32\\Tasks");
    attr = GetFileAttributesA(root);
    if (attr == INVALID_FILE_ATTRIBUTES || !(attr & FILE_ATTRIBUTE_DIRECTORY))
        return;
    ar_location(o, root);
    ar_task_dir(o, root, "", 0);
}

/*
 * Entry function of the "autoruns" applet.
 */
int nb_applet_autoruns(int argc, char **argv)
{
    struct ar_opts o;
    struct nb_getopt st;
    BOOL nt = !nb_is_win9x();
    REGSAM views[2] = {0, 0};
    int c, v, nviews = 1;

    memset(&o, 0, sizeof o);
    memset(&st, 0, sizeof st);
    while ((c = nb_getopt(argc, argv, "amc", &st)) != -1) {
        switch (c) {
        case 'a': o.services = TRUE; break;
        case 'm': o.hide_ms = TRUE; break;
        case 'c': o.csv = TRUE; break;
        default:
            ar_usage();
            return 2;
        }
    }
    if (st.index < argc) {
        ar_usage();
        return 2;
    }
    /* On 64-bit Windows, also show the 32-bit view of HKLM\Software. */
    if (nb_is_64bit_os()) {
        views[0] = KEY_WOW64_64KEY;
        views[1] = KEY_WOW64_32KEY;
        nviews = 2;
    }
    if (o.csv)
        printf("Location,Entry,Command,Image Path,Status,Company,Description\n");

    for (v = 0; v < nviews; v++)
        ar_run_keys(&o, views[v]);
    ar_startup_folder(&o, HKEY_CURRENT_USER, "Startup");
    ar_startup_folder(&o, HKEY_LOCAL_MACHINE, "Common Startup");
    if (nt) {
        ar_value(&o, HKEY_LOCAL_MACHINE, "HKLM", AR_NTCV "\\Winlogon", "Shell", FALSE, 0);
        ar_value(&o, HKEY_LOCAL_MACHINE, "HKLM", AR_NTCV "\\Winlogon", "Userinit", TRUE, 0);
        ar_value(&o, HKEY_LOCAL_MACHINE, "HKLM", AR_NTCV "\\Winlogon", "Taskman", FALSE, 0);
        ar_value(&o, HKEY_CURRENT_USER, "HKCU", AR_NTCV "\\Winlogon", "Shell", FALSE, 0);
        ar_value(&o, HKEY_CURRENT_USER, "HKCU", AR_NTCV "\\Windows", "Load", TRUE, 0);
        ar_value(&o, HKEY_CURRENT_USER, "HKCU", AR_NTCV "\\Windows", "Run", TRUE, 0);
        for (v = 0; v < nviews; v++)
            ar_value(&o, HKEY_LOCAL_MACHINE, "HKLM", AR_NTCV "\\Windows", "AppInit_DLLs",
                     TRUE, views[v]);
        ar_multi(&o, "System\\CurrentControlSet\\Control\\Session Manager", "BootExecute");
        ar_multi(&o, "System\\CurrentControlSet\\Control\\Lsa", "Authentication Packages");
        ar_multi(&o, "System\\CurrentControlSet\\Control\\Lsa", "Notification Packages");
        ar_multi(&o, "System\\CurrentControlSet\\Control\\Lsa", "Security Packages");
        for (v = 0; v < nviews; v++)
            ar_ifeo(&o, views[v]);
    } else {
        /* Windows 9x: WIN.INI and SYSTEM.INI. */
        char buf[1024];
        ar_location(&o, "WIN.INI [windows]");
        if (GetProfileStringA("windows", "load", "", buf, sizeof buf) > 0)
            ar_entry(&o, "load", buf, NULL);
        if (GetProfileStringA("windows", "run", "", buf, sizeof buf) > 0)
            ar_entry(&o, "run", buf, NULL);
        ar_location(&o, "SYSTEM.INI [boot]");
        if (GetPrivateProfileStringA("boot", "shell", "", buf, sizeof buf, "system.ini") > 0 &&
            _stricmp(buf, "explorer.exe") != 0)
            ar_entry(&o, "shell", buf, NULL);
    }
    for (v = 0; v < nviews; v++) {
        REGSAM sam = views[v];
        ar_active_setup(&o, sam);
        ar_clsid_subkeys(&o, AR_CV "\\Explorer\\Browser Helper Objects", sam);
        ar_clsid_values(&o, AR_CV "\\ShellServiceObjectDelayLoad", FALSE, sam);
        ar_clsid_values(&o, AR_CV "\\Explorer\\ShellExecuteHooks", TRUE, sam);
    }
    ar_scheduled_tasks(&o);
    if (o.services && nt) {
        ar_services(&o, FALSE);
        ar_services(&o, TRUE);
    }
    if (!o.csv)
        printf("\n%lu entries.\n", o.count);
    return 0;
}
