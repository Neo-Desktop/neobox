/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * findlinks.cpp - The "findlinks" applet. Shows the file index of a
 * file and the hard links to it.
 *
 * The functions are the same as those of FindLinks.
 *
 * Usage: findlinks file
 *
 * The list of links comes from FindFirstFileNameW (Windows Vista and
 * later). Older versions show the file index and the number of links
 * only.
 */
#include <stdio.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbutil.h"

typedef HANDLE(WINAPI *fl_first_fn)(const WCHAR *, DWORD, DWORD *, WCHAR *);
typedef BOOL(WINAPI *fl_next_fn)(HANDLE, DWORD *, WCHAR *);

/*
 * Writes the hard links of the file wpath. drive is the drive part of
 * the full path, for example "C:". FindFirstFileNameW gives each link
 * without the drive. Returns the number of links that it wrote.
 */
static int fl_list(const WCHAR *wpath, const char *drive)
{
    fl_first_fn first = (fl_first_fn)(void *)nb_proc("kernel32.dll", "FindFirstFileNameW");
    fl_next_fn next = (fl_next_fn)(void *)nb_proc("kernel32.dll", "FindNextFileNameW");
    WCHAR name[MAX_PATH * 2];
    char text[MAX_PATH * 2];
    DWORD len = MAX_PATH * 2;
    HANDLE h;
    int n = 0;

    if (first == NULL || next == NULL)
        return -1;
    h = first(wpath, 0, &len, name);
    if (h == INVALID_HANDLE_VALUE)
        return -1;
    do {
        nb_wide_to_ansi(name, lstrlenW(name), text, sizeof text);
        printf("   %s%s\n", drive, text);
        n++;
        len = MAX_PATH * 2;
    } while (next(h, &len, name));
    FindClose(h);
    return n;
}

/*
 * Entry function of the "findlinks" applet.
 */
int nb_applet_findlinks(int argc, char **argv)
{
    BY_HANDLE_FILE_INFORMATION info;
    char full[MAX_PATH], drive[3] = "";
    WCHAR wpath[MAX_PATH];
    char *part;
    HANDLE h;

    if (argc != 2) {
        fprintf(stderr, "Usage: findlinks file\n");
        return 2;
    }
    if (GetFullPathNameA(argv[1], sizeof full, full, &part) == 0) {
        nb_win_error("findlinks", argv[1], GetLastError());
        return 1;
    }
    h = CreateFileA(full, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING,
                    FILE_FLAG_BACKUP_SEMANTICS, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        nb_win_error("findlinks", full, GetLastError());
        return 1;
    }
    if (!GetFileInformationByHandle(h, &info)) {
        nb_win_error("findlinks", full, GetLastError());
        CloseHandle(h);
        return 1;
    }
    CloseHandle(h);
    printf("%s\n", full);
    printf("        Index:  0x%08lX%08lX\n", info.nFileIndexHigh, info.nFileIndexLow);
    printf("        Links:  %lu\n", info.nNumberOfLinks > 0 ? info.nNumberOfLinks - 1 : 0UL);
    if (info.nNumberOfLinks <= 1)
        return 0;
    if (full[0] != '\0' && full[1] == ':') {
        drive[0] = full[0];
        drive[1] = ':';
        drive[2] = '\0';
    }
    MultiByteToWideChar(CP_ACP, 0, full, -1, wpath, MAX_PATH);
    printf("\n");
    if (fl_list(wpath, drive) < 0)
        printf("   (This version of Windows cannot show the link names.)\n");
    return 0;
}
