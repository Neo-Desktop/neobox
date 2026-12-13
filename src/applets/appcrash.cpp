/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * appcrash.cpp - The "appcrash" applet. Shows the crash reports of
 * Windows Error Reporting.
 *
 * The functions are the same as those of AppCrashView.
 *
 * Usage: appcrash [-c] [-f folder] [text]
 *   -c    Write CSV.
 *   -f    Read the reports in this folder, not in the WER folders.
 *   text  Show only the reports with this text in the application name.
 *
 * Windows Vista and later keep each report in a "Report.wer" file in
 * the ReportArchive and ReportQueue folders of
 * "%ProgramData%\Microsoft\Windows\WER" and
 * "%LOCALAPPDATA%\Microsoft\Windows\WER". The file is UTF-16 text with
 * "name=value" lines.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbutil.h"

#define AC_MAX_FILE (256 * 1024)

/* The fields of one report. */
struct ac_report {
    char event[64];
    char time[32];
    char app[128];
    char version[64];
    char module[128];
    char code[32];
    char offset[32];
    char path[MAX_PATH];
};

/* The options of one run. */
struct ac_opts {
    BOOL csv;
    const char *filter;
    unsigned long shown;
};

/*
 * Reads a report file into a new NUL-terminated ANSI buffer. Converts
 * UTF-16 text. Returns NULL if the applet cannot read the file. The caller
 * releases the buffer with nb_free().
 */
static char *ac_read(const char *path)
{
    HANDLE h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                           OPEN_EXISTING, 0, NULL);
    DWORD size, got = 0;
    BYTE *raw;
    char *text;

    if (h == INVALID_HANDLE_VALUE)
        return NULL;
    size = GetFileSize(h, NULL);
    if (size == INVALID_FILE_SIZE || size > AC_MAX_FILE) {
        CloseHandle(h);
        return NULL;
    }
    raw = (BYTE *)nb_alloc(size + 2);
    if (raw == NULL || !ReadFile(h, raw, size, &got, NULL)) {
        nb_free(raw);
        CloseHandle(h);
        return NULL;
    }
    CloseHandle(h);
    if (got >= 2 && raw[0] == 0xFF && raw[1] == 0xFE) {
        int chars = (int)(got - 2) / 2;
        text = (char *)nb_alloc((size_t)chars * 2 + 1);
        if (text != NULL)
            nb_wide_to_ansi((const WCHAR *)(raw + 2), chars, text, chars * 2 + 1);
        nb_free(raw);
        return text;
    }
    raw[got] = '\0';
    return (char *)raw;
}

/*
 * Finds the value of the line "name=value" in text. Copies the value
 * into out (size bytes). Returns TRUE if the name is present.
 */
static BOOL ac_get(const char *text, const char *name, char *out, size_t size)
{
    size_t n = strlen(name);
    const char *p = text;

    while (*p != '\0') {
        const char *end = p;
        while (*end != '\0' && *end != '\r' && *end != '\n')
            end++;
        if ((size_t)(end - p) > n && p[n] == '=' && strncmp(p, name, n) == 0) {
            size_t len = (size_t)(end - p) - n - 1;
            if (len >= size)
                len = size - 1;
            memcpy(out, p + n + 1, len);
            out[len] = '\0';
            return TRUE;
        }
        p = end;
        while (*p == '\r' || *p == '\n')
            p++;
    }
    return FALSE;
}

/*
 * Finds the signature value with the name sig_name, for example
 * "Application Name". The report has "Sig[i].Name" and "Sig[i].Value"
 * lines. Copies the value into out (size bytes).
 */
static void ac_sig(const char *text, const char *sig_name, char *out, size_t size)
{
    int i;

    out[0] = '\0';
    for (i = 0; i < 16; i++) {
        char key[32], name[128];
        wsprintfA(key, "Sig[%d].Name", i);
        if (!ac_get(text, key, name, sizeof name))
            continue;
        if (lstrcmpiA(name, sig_name) == 0) {
            wsprintfA(key, "Sig[%d].Value", i);
            ac_get(text, key, out, size);
            return;
        }
    }
}

/*
 * Reads the fields of the report text into *r.
 */
static void ac_parse(const char *text, struct ac_report *r)
{
    char t[32];
    ULONGLONG v = 0;
    const char *p;

    memset(r, 0, sizeof *r);
    ac_get(text, "EventType", r->event, sizeof r->event);
    if (ac_get(text, "EventTime", t, sizeof t)) {
        for (p = t; *p >= '0' && *p <= '9'; p++)
            v = v * 10 + (ULONGLONG)(*p - '0');
        if (v != 0) {
            FILETIME ft;
            ft.dwLowDateTime = (DWORD)v;
            ft.dwHighDateTime = (DWORD)(v >> 32);
            nb_format_filetime(&ft, r->time);
        }
    }
    ac_sig(text, "Application Name", r->app, sizeof r->app);
    if (r->app[0] == '\0')
        ac_get(text, "AppName", r->app, sizeof r->app);
    ac_sig(text, "Application Version", r->version, sizeof r->version);
    ac_sig(text, "Fault Module Name", r->module, sizeof r->module);
    ac_sig(text, "Exception Code", r->code, sizeof r->code);
    ac_sig(text, "Exception Offset", r->offset, sizeof r->offset);
    ac_get(text, "AppPath", r->path, sizeof r->path);
}

/*
 * Returns TRUE if text has needle, with no difference between capital
 * and small letters.
 */
static BOOL ac_has(const char *text, const char *needle)
{
    size_t n = strlen(needle), i, len = strlen(text);

    for (i = 0; i + n <= len; i++)
        if (CompareStringA(LOCALE_SYSTEM_DEFAULT, NORM_IGNORECASE, text + i, (int)n, needle,
                           (int)n) == CSTR_EQUAL)
            return TRUE;
    return FALSE;
}

/*
 * Writes a CSV field: in quotes, with each quote doubled.
 */
static void ac_csv(const char *text, BOOL last)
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
 * Shows the report in the file path.
 */
static void ac_file(struct ac_opts *o, const char *path)
{
    struct ac_report r;
    char *text = ac_read(path);

    if (text == NULL)
        return;
    ac_parse(text, &r);
    nb_free(text);
    if (o->filter != NULL && !ac_has(r.app, o->filter))
        return;
    if (o->csv) {
        ac_csv(r.event, FALSE);
        ac_csv(r.time, FALSE);
        ac_csv(r.app, FALSE);
        ac_csv(r.version, FALSE);
        ac_csv(r.module, FALSE);
        ac_csv(r.code, FALSE);
        ac_csv(r.offset, FALSE);
        ac_csv(r.path, FALSE);
        ac_csv(path, TRUE);
    } else {
        printf("%s  %s  %s\n", r.time, r.event, r.app[0] != '\0' ? r.app : "(unknown)");
        if (r.version[0] != '\0')
            printf("    Version:          %s\n", r.version);
        if (r.module[0] != '\0')
            printf("    Fault module:     %s\n", r.module);
        if (r.code[0] != '\0')
            printf("    Exception code:   %s\n", r.code);
        if (r.offset[0] != '\0')
            printf("    Exception offset: %s\n", r.offset);
        if (r.path[0] != '\0')
            printf("    Path:             %s\n", r.path);
        printf("    Report:           %s\n\n", path);
    }
    o->shown++;
}

/*
 * Shows the reports in the subfolders of folder (each subfolder has
 * one Report.wer file). Also reads folder\Report.wer.
 */
static void ac_folder(struct ac_opts *o, const char *folder)
{
    char pattern[MAX_PATH], path[MAX_PATH];
    WIN32_FIND_DATAA fd;
    HANDLE f;

    if (snprintf(path, sizeof path, "%s\\Report.wer", folder) < (int)sizeof path &&
        GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES)
        ac_file(o, path);
    if (snprintf(pattern, sizeof pattern, "%s\\*", folder) >= (int)sizeof pattern)
        return;
    f = FindFirstFileA(pattern, &fd);
    if (f == INVALID_HANDLE_VALUE)
        return;
    do {
        if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0 || fd.cFileName[0] == '.')
            continue;
        if (snprintf(path, sizeof path, "%s\\%s\\Report.wer", folder, fd.cFileName) >=
            (int)sizeof path)
            continue;
        ac_file(o, path);
    } while (FindNextFileA(f, &fd));
    FindClose(f);
}

/*
 * Shows the reports of the WER folders under the folder that the
 * environment variable var names.
 */
static void ac_wer(struct ac_opts *o, const char *var)
{
    static const char *const subs[] = {"ReportArchive", "ReportQueue"};
    char base[MAX_PATH], folder[MAX_PATH];
    DWORD n = GetEnvironmentVariableA(var, base, sizeof base);
    int i;

    if (n == 0 || n >= sizeof base)
        return;
    for (i = 0; i < 2; i++)
        if (snprintf(folder, sizeof folder, "%s\\Microsoft\\Windows\\WER\\%s", base, subs[i]) <
            (int)sizeof folder)
            ac_folder(o, folder);
}

/*
 * Entry function of the "appcrash" applet.
 */
int nb_applet_appcrash(int argc, char **argv)
{
    struct ac_opts o;
    struct nb_getopt go;
    const char *folder = NULL;
    BOOL bad = FALSE;
    int c;

    memset(&o, 0, sizeof o);
    memset(&go, 0, sizeof go);
    while ((c = nb_getopt(argc, argv, "cf:", &go)) != -1) {
        switch (c) {
        case 'c': o.csv = TRUE; break;
        case 'f': folder = go.arg; break;
        default: bad = TRUE; break;
        }
    }
    if (bad || go.index < argc - 1) {
        fprintf(stderr, "Usage: appcrash [-c] [-f folder] [text]\n"
                        "  -c    Write CSV.\n"
                        "  -f    Read the reports in this folder.\n"
                        "  text  Show only the reports with this text in the application name.\n");
        return 2;
    }
    if (go.index == argc - 1)
        o.filter = argv[go.index];
    if (o.csv)
        printf("\"Event type\",\"Time\",\"Application\",\"Version\",\"Fault module\","
               "\"Exception code\",\"Exception offset\",\"Path\",\"Report\"\n");
    if (folder != NULL) {
        if (GetFileAttributesA(folder) == INVALID_FILE_ATTRIBUTES) {
            nb_win_error("appcrash", folder, GetLastError());
            return 1;
        }
        ac_folder(&o, folder);
    } else {
        ac_wer(&o, "ProgramData");
        ac_wer(&o, "LOCALAPPDATA");
    }
    if (!o.csv)
        printf("%lu reports\n", o.shown);
    return 0;
}
