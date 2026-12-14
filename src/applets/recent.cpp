/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * recent.cpp - The "recent" applet. Shows the files that the user
 * opened recently, and the commands of the Run box.
 *
 * The functions are the same as those of RecentFilesView.
 *
 * Usage: recent [-c] [-n count] [-f folder]
 *   -c  Write CSV.
 *   -n  Show only the newest "count" files.
 *   -f  Read the shortcuts in this folder, not in the Recent folder of
 *       the user. The applet then does not show the Run box commands.
 *
 * Windows makes a shortcut in the Recent folder for each document that
 * the user opens. The time of the shortcut is the time of the last
 * open. The Run box commands come from the RunMRU key.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nblnk.h"
#include "../lib/nbutil.h"

#define RC_RUNMRU "Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\RunMRU"

/* One recent file. */
struct rc_item {
    ULONGLONG time; /* Time of the shortcut, in 100 ns since 1601. */
    char target[MAX_PATH * 2];
    char link[MAX_PATH];
};

typedef BOOL(WINAPI *rc_folder_fn)(HWND, char *, int, BOOL);

/*
 * Compares two items, newest first. This is the compare function for
 * qsort.
 */
static int rc_compare(const void *a, const void *b)
{
    const struct rc_item *x = (const struct rc_item *)a, *y = (const struct rc_item *)b;

    if (x->time == y->time)
        return 0;
    return x->time > y->time ? -1 : 1;
}

/*
 * Finds the Recent folder of the user and writes it into out (size
 * bytes). Returns FALSE if the folder is not known.
 */
static BOOL rc_recent_folder(char *out, DWORD size)
{
    rc_folder_fn fn = (rc_folder_fn)(void *)nb_proc("shell32.dll", "SHGetSpecialFolderPathA");
    char base[MAX_PATH];
    DWORD n;

    if (fn != NULL && size >= MAX_PATH && fn(NULL, out, 0x0008 /* CSIDL_RECENT */, FALSE))
        return TRUE;
    n = GetEnvironmentVariableA("APPDATA", base, sizeof base);
    if (n > 0 && n < sizeof base) {
        snprintf(out, size, "%s\\Microsoft\\Windows\\Recent", base);
        if (GetFileAttributesA(out) != INVALID_FILE_ATTRIBUTES)
            return TRUE;
    }
    n = GetEnvironmentVariableA("USERPROFILE", base, sizeof base);
    if (n > 0 && n < sizeof base) {
        snprintf(out, size, "%s\\Recent", base);
        if (GetFileAttributesA(out) != INVALID_FILE_ATTRIBUTES)
            return TRUE;
    }
    n = GetWindowsDirectoryA(base, sizeof base);
    if (n > 0 && n < sizeof base) {
        snprintf(out, size, "%s\\Recent", base);
        if (GetFileAttributesA(out) != INVALID_FILE_ATTRIBUTES)
            return TRUE;
    }
    return FALSE;
}

/*
 * Reads each shortcut in the folder dir. Returns a new array that the
 * caller releases with nb_free(), and sets *count.
 */
static struct rc_item *rc_read(const char *dir, DWORD *count)
{
    struct rc_item *items = NULL;
    DWORD n = 0, cap = 0;
    char pattern[MAX_PATH];
    WIN32_FIND_DATAA fd;
    HANDLE f;

    *count = 0;
    if (snprintf(pattern, sizeof pattern, "%s\\*.lnk", dir) >= (int)sizeof pattern)
        return NULL;
    f = FindFirstFileA(pattern, &fd);
    if (f == INVALID_HANDLE_VALUE)
        return NULL;
    do {
        struct nb_lnk k;
        char path[MAX_PATH];
        if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0 ||
            snprintf(path, sizeof path, "%s\\%s", dir, fd.cFileName) >= (int)sizeof path)
            continue;
        if (n == cap) {
            struct rc_item *more;
            cap = cap == 0 ? 64 : cap * 2;
            more = (struct rc_item *)nb_realloc(items, cap * sizeof *items);
            if (more == NULL)
                break;
            items = more;
        }
        memset(&items[n], 0, sizeof items[n]);
        items[n].time = ((ULONGLONG)fd.ftLastWriteTime.dwHighDateTime << 32) |
                        fd.ftLastWriteTime.dwLowDateTime;
        lstrcpynA(items[n].link, fd.cFileName, sizeof items[n].link);
        if (nb_lnk_read_file(path, &k) && k.target[0] != '\0')
            lstrcpynA(items[n].target, k.target, sizeof items[n].target);
        else
            /* A shortcut to a virtual item (no file path): show its name. */
            lstrcpynA(items[n].target, fd.cFileName, sizeof items[n].target);
        n++;
    } while (FindNextFileA(f, &fd));
    FindClose(f);
    if (items != NULL)
        qsort(items, n, sizeof *items, rc_compare);
    *count = n;
    return items;
}

/*
 * Writes a CSV field: in quotes, with each quote doubled.
 */
static void rc_csv(const char *text, BOOL last)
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
 * Writes the commands of the Run box, in the order of the MRUList value
 * (newest first).
 */
static void rc_runmru(BOOL csv)
{
    char order[64], cmd[1024];
    DWORD type, len = sizeof order - 1;
    HKEY hk;
    int i;

    if (RegOpenKeyExA(HKEY_CURRENT_USER, RC_RUNMRU, 0, KEY_READ, &hk) != ERROR_SUCCESS)
        return;
    if (RegQueryValueExA(hk, "MRUList", NULL, &type, (BYTE *)order, &len) != ERROR_SUCCESS ||
        type != REG_SZ) {
        RegCloseKey(hk);
        return;
    }
    order[len] = '\0';
    if (!csv)
        printf("\nRun box commands (newest first):\n");
    for (i = 0; order[i] != '\0'; i++) {
        char name[2];
        size_t n;
        name[0] = order[i];
        name[1] = '\0';
        len = sizeof cmd - 1;
        if (RegQueryValueExA(hk, name, NULL, &type, (BYTE *)cmd, &len) != ERROR_SUCCESS ||
            type != REG_SZ)
            continue;
        cmd[len] = '\0';
        /* Each command ends with "\1". */
        n = strlen(cmd);
        if (n >= 2 && cmd[n - 2] == '\\' && cmd[n - 1] == '1')
            cmd[n - 2] = '\0';
        if (csv) {
            rc_csv("", FALSE);
            rc_csv("Run box", FALSE);
            rc_csv(cmd, FALSE);
            rc_csv("", TRUE);
        } else {
            printf("    %s\n", cmd);
        }
    }
    RegCloseKey(hk);
}

/*
 * Entry function of the "recent" applet.
 */
int nb_applet_recent(int argc, char **argv)
{
    struct rc_item *items;
    struct nb_getopt go;
    const char *folder = NULL;
    char dir[MAX_PATH];
    unsigned long limit = 0;
    BOOL csv = FALSE, bad = FALSE;
    DWORD count, i;
    int c;

    memset(&go, 0, sizeof go);
    while ((c = nb_getopt(argc, argv, "cn:f:", &go)) != -1) {
        switch (c) {
        case 'c': csv = TRUE; break;
        case 'f': folder = go.arg; break;
        case 'n':
            if (!nb_parse_ulong(go.arg, &limit))
                bad = TRUE;
            break;
        default: bad = TRUE; break;
        }
    }
    if (bad || go.index < argc) {
        fprintf(stderr, "Usage: recent [-c] [-n count] [-f folder]\n"
                        "  -c  Write CSV.\n"
                        "  -n  Show only the newest \"count\" files.\n"
                        "  -f  Read the shortcuts in this folder.\n");
        return 2;
    }
    if (folder != NULL) {
        lstrcpynA(dir, folder, sizeof dir);
    } else if (!rc_recent_folder(dir, sizeof dir)) {
        fprintf(stderr, "recent: cannot find the Recent folder\n");
        return 1;
    }
    {
        size_t n = strlen(dir);
        while (n > 3 && (dir[n - 1] == '\\' || dir[n - 1] == '/'))
            dir[--n] = '\0';
    }
    items = rc_read(dir, &count);
    if (limit != 0 && count > limit)
        count = (DWORD)limit;
    if (csv)
        printf("\"Opened\",\"Source\",\"File\",\"Shortcut\"\n");
    else
        printf("Recent files in %s (newest first):\n", dir);
    for (i = 0; i < count; i++) {
        char when[32];
        FILETIME ft;
        ft.dwLowDateTime = (DWORD)items[i].time;
        ft.dwHighDateTime = (DWORD)(items[i].time >> 32);
        nb_format_filetime(&ft, when);
        if (csv) {
            rc_csv(when, FALSE);
            rc_csv("Recent folder", FALSE);
            rc_csv(items[i].target, FALSE);
            rc_csv(items[i].link, TRUE);
        } else {
            printf("    %s  %s\n", when, items[i].target);
        }
    }
    if (!csv)
        printf("%lu files\n", (unsigned long)count);
    nb_free(items);
    if (folder == NULL)
        rc_runmru(csv);
    return 0;
}
