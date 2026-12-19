/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * opensave.cpp - The "opensave" applet. Shows the files that the user
 * selected in the standard Open and Save As boxes of Windows.
 *
 * The functions are the same as those of OpenSaveFilesView.
 *
 * Usage: opensave [-l] [-c] [text]
 *   -l    Also show the last folder of each program (LastVisited).
 *   -c    Write CSV.
 *   text  Show only the files whose path contains this text.
 *
 * The data comes from the ComDlg32 key of the current user:
 * OpenSavePidlMRU and LastVisitedPidlMRU (Windows Vista and later,
 * item ID lists), or OpenSaveMRU and LastVisitedMRU (Windows 98 to XP,
 * text). The time is the time of the last change of the key: it is
 * correct only for the newest file of each extension.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbutil.h"

#define OS_KEY "Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\ComDlg32\\"

typedef BOOL(WINAPI *os_path_fn)(const void *, LPSTR);

/* The settings and the shell function. */
static struct {
    BOOL csv;
    const char *filter;
    os_path_fn pidl_path;
    unsigned long shown;
} os;

/*
 * Writes one row: the list, the extension or program, the order, the
 * path and the time.
 */
static void os_row(const char *list, const char *ext, unsigned order, const char *path,
                   const char *when)
{
    char num[16];

    if (os.filter != NULL && !nb_contains(path, os.filter))
        return;
    os.shown++;
    sprintf(num, "%u", order);
    if (os.csv) {
        nb_csv_field(list, FALSE);
        nb_csv_field(ext, FALSE);
        nb_csv_field(num, FALSE);
        nb_csv_field(path, FALSE);
        nb_csv_field(when, TRUE);
    } else {
        printf("%-12s %-10s %3s  %-19s  %s\n", list, ext, num, when, path);
    }
}

/*
 * Converts an item ID list to a path in out (MAX_PATH bytes). Returns
 * FALSE if the list is not a file system path.
 */
static BOOL os_pidl(const BYTE *data, DWORD len, char *out)
{
    out[0] = '\0';
    if (os.pidl_path == NULL || len < 2)
        return FALSE;
    return os.pidl_path(data, out) && out[0] != '\0';
}

/*
 * Reads the order of a "MRUListEx" value (DWORD numbers that end with
 * 0xFFFFFFFF) into order. Returns the count.
 */
static int os_order_ex(HKEY k, DWORD *order, int max)
{
    DWORD size = (DWORD)(max * sizeof(DWORD)), type, i;
    int n = 0;

    if (RegQueryValueExA(k, "MRUListEx", NULL, &type, (BYTE *)order, &size) != ERROR_SUCCESS)
        return 0;
    for (i = 0; i < size / sizeof(DWORD) && order[i] != 0xFFFFFFFF; i++)
        n++;
    return n;
}

/*
 * Writes the time of the last change of key k into when.
 */
static void os_key_time(HKEY k, char *when)
{
    FILETIME ft;

    when[0] = '\0';
    if (RegQueryInfoKeyA(k, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, &ft) ==
        ERROR_SUCCESS)
        nb_format_filetime(&ft, when);
}

/*
 * Shows one extension key of OpenSavePidlMRU (Vista and later).
 */
static void os_pidl_ext(HKEY k, const char *ext)
{
    DWORD order[256];
    char when[32];
    int n = os_order_ex(k, order, 256), i;

    os_key_time(k, when);
    for (i = 0; i < n; i++) {
        BYTE data[4096];
        char name[16], path[MAX_PATH];
        DWORD size = sizeof data, type;
        sprintf(name, "%lu", (unsigned long)order[i]);
        if (RegQueryValueExA(k, name, NULL, &type, data, &size) != ERROR_SUCCESS)
            continue;
        if (!os_pidl(data, size, path))
            lstrcpyA(path, "(not a file system path)");
        os_row("Open/Save", ext, (unsigned)i + 1, path, i == 0 ? when : "");
    }
}

/*
 * Shows one extension key of OpenSaveMRU (98 to XP). The "MRUList"
 * value gives the order as letters.
 */
static void os_text_ext(HKEY k, const char *ext)
{
    char list[64], when[32];
    DWORD size = sizeof list, type;
    int i;

    if (RegQueryValueExA(k, "MRUList", NULL, &type, (BYTE *)list, &size) != ERROR_SUCCESS)
        return;
    list[sizeof list - 1] = '\0';
    os_key_time(k, when);
    for (i = 0; list[i] != '\0'; i++) {
        char name[2] = {list[i], '\0'}, path[MAX_PATH * 2];
        DWORD psize = sizeof path;
        if (RegQueryValueExA(k, name, NULL, &type, (BYTE *)path, &psize) == ERROR_SUCCESS)
            os_row("Open/Save", ext, (unsigned)i + 1, path, i == 0 ? when : "");
    }
}

/*
 * Shows the subkeys (one for each extension, and "*") of an MRU key.
 * pidl selects the Vista format.
 */
static void os_mru(const char *sub, BOOL pidl)
{
    char key[256];
    HKEY root;
    DWORD i;

    _snprintf(key, sizeof key, "%s%s", OS_KEY, sub);
    key[sizeof key - 1] = '\0';
    if (RegOpenKeyExA(HKEY_CURRENT_USER, key, 0, KEY_READ, &root) != ERROR_SUCCESS)
        return;
    for (i = 0;; i++) {
        char ext[128];
        DWORD len = sizeof ext;
        HKEY k;
        if (RegEnumKeyExA(root, i, ext, &len, NULL, NULL, NULL, NULL) != ERROR_SUCCESS)
            break;
        if (RegOpenKeyExA(root, ext, 0, KEY_READ, &k) != ERROR_SUCCESS)
            continue;
        if (pidl)
            os_pidl_ext(k, ext);
        else
            os_text_ext(k, ext);
        RegCloseKey(k);
    }
    RegCloseKey(root);
}

/*
 * Shows LastVisitedPidlMRU (Vista and later): each value is the
 * program name (UTF-16, with a 0) followed by the item ID list of the
 * folder.
 */
static void os_last_visited(void)
{
    DWORD order[256];
    char when[32];
    HKEY k;
    int n, i;

    if (RegOpenKeyExA(HKEY_CURRENT_USER, OS_KEY "LastVisitedPidlMRU", 0, KEY_READ, &k) !=
        ERROR_SUCCESS)
        return;
    n = os_order_ex(k, order, 256);
    os_key_time(k, when);
    for (i = 0; i < n; i++) {
        BYTE data[4096];
        char name[16], prog[MAX_PATH], path[MAX_PATH];
        DWORD size = sizeof data, type, w = 0;
        sprintf(name, "%lu", (unsigned long)order[i]);
        if (RegQueryValueExA(k, name, NULL, &type, data, &size) != ERROR_SUCCESS)
            continue;
        while (w + 1 < size && (data[w] != 0 || data[w + 1] != 0))
            w += 2;
        nb_wide_to_ansi((const WCHAR *)data, (int)(w / 2), prog, sizeof prog);
        w += 2;
        if (w >= size || !os_pidl(data + w, size - w, path))
            lstrcpyA(path, "(not a file system path)");
        os_row("LastVisited", prog, (unsigned)i + 1, path, i == 0 ? when : "");
    }
    RegCloseKey(k);
}

/*
 * Entry function of the "opensave" applet.
 */
int nb_applet_opensave(int argc, char **argv)
{
    struct nb_getopt go;
    BOOL last = FALSE;
    int c;

    memset(&os, 0, sizeof os);
    memset(&go, 0, sizeof go);
    while ((c = nb_getopt(argc, argv, "lc", &go)) != -1) {
        if (c == 'l')
            last = TRUE;
        else if (c == 'c')
            os.csv = TRUE;
        else {
            fprintf(stderr, "Usage: opensave [-l] [-c] [text]\n");
            return 2;
        }
    }
    if (argc - go.index > 1) {
        fprintf(stderr, "Usage: opensave [-l] [-c] [text]\n");
        return 2;
    }
    if (go.index < argc)
        os.filter = argv[go.index];
    os.pidl_path = (os_path_fn)(void *)nb_proc("shell32.dll", "SHGetPathFromIDListA");
    if (os.csv)
        printf("\"List\",\"Extension\",\"Order\",\"Path\",\"Time\"\n");
    os_mru("OpenSavePidlMRU", TRUE);
    os_mru("OpenSaveMRU", FALSE);
    if (last)
        os_last_visited();
    if (!os.csv)
        fprintf(stderr, "opensave: %lu items\n", os.shown);
    return 0;
}
