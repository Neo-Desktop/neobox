/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * diskext.cpp - The "diskext" applet. Shows the disks and the areas of
 * the disks that each volume uses.
 *
 * The functions are the same as those of DiskExt.
 *
 * Usage: diskext [drive ...]
 *   drive  Show only these drives, for example "c" or "d:".
 *
 * The applet uses IOCTL_VOLUME_GET_VOLUME_DISK_EXTENTS (Windows 2000
 * and later). A spanned or striped volume has more than one extent.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbutil.h"

#define DE_IOCTL_VOLUME_GET_VOLUME_DISK_EXTENTS 0x00560000
#define DE_MAX_EXTENTS 32

/* DISK_EXTENT. */
struct de_extent {
    DWORD disk;
    LARGE_INTEGER start;
    LARGE_INTEGER length;
};

/* VOLUME_DISK_EXTENTS with space for DE_MAX_EXTENTS extents. */
struct de_extents {
    DWORD count;
    DWORD pad; /* The extents are 8-byte aligned. */
    struct de_extent extents[DE_MAX_EXTENTS];
};

/*
 * Shows the extents of one drive (letter is 'A' to 'Z'). Returns FALSE
 * on error.
 */
static BOOL de_show(char letter)
{
    char path[8], start[32], length[32];
    struct de_extents ext;
    HANDLE h;
    DWORD got = 0, i;
    BOOL ok;

    sprintf(path, "\\\\.\\%c:", letter);
    h = CreateFileA(path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        nb_win_error("diskext", path, GetLastError());
        return FALSE;
    }
    memset(&ext, 0, sizeof ext);
    ok = DeviceIoControl(h, DE_IOCTL_VOLUME_GET_VOLUME_DISK_EXTENTS, NULL, 0, &ext, sizeof ext,
                         &got, NULL);
    CloseHandle(h);
    printf("Volume %c:\n", letter);
    if (!ok) {
        printf("  (no disk extents: %lu)\n", (unsigned long)GetLastError());
        return FALSE;
    }
    printf("  Extents: %lu\n", (unsigned long)ext.count);
    for (i = 0; i < ext.count && i < DE_MAX_EXTENTS; i++) {
        nb_format_u64((ULONGLONG)ext.extents[i].start.QuadPart, start, TRUE);
        nb_format_u64((ULONGLONG)ext.extents[i].length.QuadPart, length, TRUE);
        printf("  Extent [%lu]:\n", (unsigned long)(i + 1));
        printf("    Disk:   %lu\n", (unsigned long)ext.extents[i].disk);
        printf("    Offset: %s\n", start);
        printf("    Length: %s\n", length);
    }
    return TRUE;
}

/*
 * Entry function of the "diskext" applet.
 */
int nb_applet_diskext(int argc, char **argv)
{
    int i, failures = 0;

    if (argc > 1 && (argv[1][0] == '-' || argv[1][0] == '/')) {
        fprintf(stderr, "Usage: diskext [drive ...]\n");
        return 2;
    }
    if (argc > 1) {
        for (i = 1; i < argc; i++) {
            char letter = argv[i][0];
            if (letter >= 'a' && letter <= 'z')
                letter = (char)(letter - 'a' + 'A');
            if (letter < 'A' || letter > 'Z' || (argv[i][1] != '\0' && argv[i][1] != ':')) {
                fprintf(stderr, "diskext: %s: not a drive letter\n", argv[i]);
                failures++;
            } else if (!de_show(letter)) {
                failures++;
            }
        }
        return failures ? 1 : 0;
    }
    {
        DWORD drives = GetLogicalDrives();
        for (i = 0; i < 26; i++) {
            char root[4] = {(char)('A' + i), ':', '\\', '\0'};
            UINT type;
            if (!(drives & (1UL << i)))
                continue;
            type = GetDriveTypeA(root);
            if (type == DRIVE_FIXED || type == DRIVE_REMOVABLE)
                de_show((char)('A' + i));
        }
    }
    return 0;
}
