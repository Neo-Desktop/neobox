/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * executed.cpp - The "executed" applet. Shows the programs that the
 * user started, from the traces that Windows keeps.
 *
 * The functions are the same as those of ExecutedProgramsList.
 *
 * Usage: executed [-c] [text]
 *   -c    Write CSV.
 *   text  Show only the programs with this text in the path.
 *
 * The applet reads these sources:
 *   UserAssist  Programs that the user started from Explorer, with the
 *               run count and the last run time. The names are ROT13
 *               text.
 *   MuiCache    Programs that Windows showed a name for.
 *   Prefetch    The prefetch files of Windows XP and later. The applet
 *               can read this folder only as an administrator.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbutil.h"

#define EX_USERASSIST "Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\UserAssist"
#define EX_MUICACHE_NEW "Software\\Classes\\Local Settings\\Software\\Microsoft\\Windows\\Shell\\MuiCache"
#define EX_MUICACHE_OLD "Software\\Microsoft\\Windows\\ShellNoRoam\\MUICache"

/* The options of one run. */
struct ex_opts {
    BOOL csv;
    const char *filter;
    unsigned long shown;
};

/*
 * Decodes ROT13 text in place. Only the letters change.
 */
static void ex_rot13(char *s)
{
    for (; *s != '\0'; s++) {
        char c = *s;
        if (c >= 'a' && c <= 'z')
            *s = (char)('a' + (c - 'a' + 13) % 26);
        else if (c >= 'A' && c <= 'Z')
            *s = (char)('A' + (c - 'A' + 13) % 26);
    }
}

/*
 * Replaces a known folder GUID at the start of path (Windows 7 and
 * later write paths as "{GUID}\name.exe") with the folder path. Writes
 * the result into out (size bytes).
 */
static void ex_known_folder(const char *path, char *out, size_t size)
{
    static const struct {
        const char *guid;
        const char *var;
        const char *sub;
    } folders[] = {
        {"{6D809377-6AF0-444B-8957-A3773F02200E}", "ProgramW6432", ""},
        {"{7C5A40EF-A0FB-4BFC-874A-C0F2E0B9FA8E}", "ProgramFiles(x86)", ""},
        {"{905e63b6-c1bf-494e-b29c-65b732d3d21a}", "ProgramFiles", ""},
        {"{1AC14E77-02E7-4E5D-B744-2EB1AE5198B7}", "SystemRoot", "\\System32"},
        {"{D65231B0-B2F1-4857-A4CE-A8E7C6EA7D27}", "SystemRoot", "\\SysWOW64"},
        {"{F38BF404-1D43-42F2-9305-67DE0B28FC23}", "SystemRoot", ""},
    };
    size_t i;

    for (i = 0; i < sizeof folders / sizeof folders[0]; i++) {
        char base[MAX_PATH];
        DWORD n;
        if (CompareStringA(LOCALE_SYSTEM_DEFAULT, NORM_IGNORECASE, path, 38, folders[i].guid,
                           38) != CSTR_EQUAL)
            continue;
        n = GetEnvironmentVariableA(folders[i].var, base, sizeof base);
        if (n == 0 || n >= sizeof base)
            break;
        snprintf(out, size, "%s%s%s", base, folders[i].sub, path + 38);
        out[size - 1] = '\0';
        return;
    }
    lstrcpynA(out, path, (int)size);
}

/*
 * Returns TRUE if text has needle, with no difference between capital
 * and small letters.
 */
static BOOL ex_has(const char *text, const char *needle)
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
static void ex_csv(const char *text, BOOL last)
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
 * Writes one result. count and when can be "".
 */
static void ex_show(struct ex_opts *o, const char *path, const char *source, const char *count,
                    const char *when)
{
    if (o->filter != NULL && !ex_has(path, o->filter))
        return;
    if (o->csv) {
        ex_csv(path, FALSE);
        ex_csv(source, FALSE);
        ex_csv(count, FALSE);
        ex_csv(when, TRUE);
    } else {
        printf("%-20s %-11s %5s  %s\n", when, source, count, path);
    }
    o->shown++;
}

/*
 * Reads the UserAssist "Count" keys. The data of each value has the run
 * count and the last run time. On Windows 7 and later, the data has 72
 * bytes: the count is at offset 4 and the time at offset 60. On
 * Windows XP, the data has 16 bytes: the count plus 5 is at offset 4
 * and the time at offset 8.
 */
static void ex_userassist(struct ex_opts *o)
{
    HKEY ua;
    DWORD i;

    if (RegOpenKeyExA(HKEY_CURRENT_USER, EX_USERASSIST, 0, KEY_READ, &ua) != ERROR_SUCCESS)
        return;
    for (i = 0;; i++) {
        char guid[64], sub[128];
        DWORD len = sizeof guid, j;
        HKEY hk;
        if (RegEnumKeyExA(ua, i, guid, &len, NULL, NULL, NULL, NULL) != ERROR_SUCCESS)
            break;
        snprintf(sub, sizeof sub, "%s\\Count", guid);
        if (RegOpenKeyExA(ua, sub, 0, KEY_READ, &hk) != ERROR_SUCCESS)
            continue;
        for (j = 0;; j++) {
            char name[1024], path[MAX_PATH * 2], count[16] = "", when[32] = "";
            BYTE data[128];
            DWORD nlen = sizeof name, dlen = sizeof data, type;
            const char *p;
            ULONGLONG t = 0;
            unsigned long runs = 0;
            LONG rc = RegEnumValueA(hk, j, name, &nlen, NULL, &type, data, &dlen);
            if (rc == ERROR_NO_MORE_ITEMS)
                break;
            if (rc != ERROR_SUCCESS || type != REG_BINARY)
                continue;
            ex_rot13(name);
            p = name;
            if (strncmp(p, "UEME_", 5) == 0) {
                /* Windows XP: "UEME_RUNPATH:C:\x.exe". Other UEME_ names are not programs. */
                if (strncmp(p, "UEME_RUNPATH:", 13) != 0)
                    continue;
                p += 13;
            }
            if (dlen >= 68) {
                runs = *(const DWORD *)(data + 4);
                t = *(const ULONGLONG *)(data + 60);
            } else if (dlen >= 16) {
                runs = *(const DWORD *)(data + 4);
                runs = runs >= 5 ? runs - 5 : runs;
                t = *(const ULONGLONG *)(data + 8);
            }
            wsprintfA(count, "%lu", runs);
            if (t != 0) {
                FILETIME ft;
                ft.dwLowDateTime = (DWORD)t;
                ft.dwHighDateTime = (DWORD)(t >> 32);
                nb_format_filetime(&ft, when);
            }
            ex_known_folder(p, path, sizeof path);
            ex_show(o, path, "UserAssist", count, when);
        }
        RegCloseKey(hk);
    }
    RegCloseKey(ua);
}

/*
 * Reads the program paths of a MuiCache key. On Windows 7 and later,
 * each value name is "path.FriendlyAppName" or "path.ApplicationCompany".
 */
static void ex_muicache(struct ex_opts *o, const char *key)
{
    HKEY hk;
    DWORD i;

    if (RegOpenKeyExA(HKEY_CURRENT_USER, key, 0, KEY_READ, &hk) != ERROR_SUCCESS)
        return;
    for (i = 0;; i++) {
        char name[1024];
        DWORD nlen = sizeof name;
        char *dot;
        LONG rc = RegEnumValueA(hk, i, name, &nlen, NULL, NULL, NULL, NULL);
        if (rc == ERROR_NO_MORE_ITEMS)
            break;
        if (rc != ERROR_SUCCESS || name[0] == '@' || strncmp(name, "Lang", 4) == 0)
            continue;
        dot = strrchr(name, '.');
        if (dot != NULL && lstrcmpiA(dot, ".ApplicationCompany") == 0)
            continue;
        if (dot != NULL && lstrcmpiA(dot, ".FriendlyAppName") == 0)
            *dot = '\0';
        ex_show(o, name, "MuiCache", "", "");
    }
    RegCloseKey(hk);
}

/*
 * Lists the prefetch files of Windows. The name of each file is the
 * program name and a hash of its path. The file time is the last run.
 */
static void ex_prefetch(struct ex_opts *o)
{
    char pattern[MAX_PATH];
    WIN32_FIND_DATAA fd;
    UINT n = GetWindowsDirectoryA(pattern, MAX_PATH - 16);
    HANDLE f;

    if (n == 0 || n >= MAX_PATH - 16)
        return;
    lstrcatA(pattern, "\\Prefetch\\*.pf");
    f = FindFirstFileA(pattern, &fd);
    if (f == INVALID_HANDLE_VALUE)
        return;
    do {
        char when[32], name[MAX_PATH], *dash;
        lstrcpynA(name, fd.cFileName, sizeof name);
        dash = strrchr(name, '-');
        if (dash != NULL)
            *dash = '\0';
        nb_format_filetime(&fd.ftLastWriteTime, when);
        ex_show(o, name, "Prefetch", "", when);
    } while (FindNextFileA(f, &fd));
    FindClose(f);
}

/*
 * Entry function of the "executed" applet.
 */
int nb_applet_executed(int argc, char **argv)
{
    struct ex_opts o;
    struct nb_getopt go;
    BOOL bad = FALSE;
    int c;

    memset(&o, 0, sizeof o);
    memset(&go, 0, sizeof go);
    while ((c = nb_getopt(argc, argv, "c", &go)) != -1) {
        if (c == 'c')
            o.csv = TRUE;
        else
            bad = TRUE;
    }
    if (bad || go.index < argc - 1) {
        fprintf(stderr, "Usage: executed [-c] [text]\n"
                        "  -c    Write CSV.\n"
                        "  text  Show only the programs with this text in the path.\n");
        return 2;
    }
    if (go.index == argc - 1)
        o.filter = argv[go.index];
    if (o.csv)
        printf("\"Program\",\"Source\",\"Run count\",\"Last run\"\n");
    else
        printf("%-20s %-11s %5s  %s\n", "Last run", "Source", "Runs", "Program");
    ex_userassist(&o);
    ex_muicache(&o, EX_MUICACHE_NEW);
    ex_muicache(&o, EX_MUICACHE_OLD);
    ex_prefetch(&o);
    if (!o.csv)
        printf("\n%lu entries\n", o.shown);
    return 0;
}
