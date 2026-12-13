/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * sync.cpp - The "sync" applet. Writes the cached data of drives to
 * the disk.
 *
 * The functions are the same as those of Sync.
 *
 * Usage: sync [-r] [-e] [drive ...]
 *   -r     Flush the removable drives too.
 *   -e     Eject the removable drives after the flush (NT family).
 *   drive  Flush only these drives, for example "c" or "d:".
 *
 * Without drives, the applet flushes all fixed drives (and with -r, the
 * removable drives). On the NT family, it calls FlushFileBuffers on the
 * volume; this needs administrator rights. Windows 9x has no volume
 * handle to flush and writes its disk cache by itself, so the applet
 * only writes a note.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbutil.h"

#define SY_IOCTL_STORAGE_EJECT_MEDIA 0x002D4808
#define SY_FSCTL_LOCK_VOLUME 0x00090018
#define SY_FSCTL_DISMOUNT_VOLUME 0x00090020

/*
 * Writes the usage text to standard error.
 */
static void sy_usage(void)
{
    fprintf(stderr, "Usage: sync [-r] [-e] [drive ...]\n"
                    "  -r  Flush the removable drives too.\n"
                    "  -e  Eject the removable drives after the flush.\n");
}

/*
 * Flushes one drive (letter is 'A' to 'Z') and ejects it if eject is
 * TRUE. Returns TRUE on success.
 */
static BOOL sy_flush(char letter, BOOL eject)
{
    char path[8];
    HANDLE h;
    DWORD got;
    BOOL ok;

    sprintf(path, "\\\\.\\%c:", letter);
    h = CreateFileA(path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                    OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        nb_win_error("sync", path, GetLastError());
        return FALSE;
    }
    printf("Flushing: %c\n", letter);
    ok = FlushFileBuffers(h);
    if (!ok)
        nb_win_error("sync", "cannot flush the drive", GetLastError());
    if (ok && eject) {
        if (DeviceIoControl(h, SY_FSCTL_LOCK_VOLUME, NULL, 0, NULL, 0, &got, NULL) &&
            DeviceIoControl(h, SY_FSCTL_DISMOUNT_VOLUME, NULL, 0, NULL, 0, &got, NULL) &&
            DeviceIoControl(h, SY_IOCTL_STORAGE_EJECT_MEDIA, NULL, 0, NULL, 0, &got, NULL)) {
            printf("Ejected:  %c\n", letter);
        } else {
            nb_win_error("sync", "cannot eject the drive", GetLastError());
            ok = FALSE;
        }
    }
    CloseHandle(h);
    return ok;
}

/*
 * Entry function of the "sync" applet.
 */
int nb_applet_sync(int argc, char **argv)
{
    struct nb_getopt st;
    BOOL removable = FALSE, eject = FALSE;
    int c, i, failures = 0;

    memset(&st, 0, sizeof st);
    while ((c = nb_getopt(argc, argv, "re", &st)) != -1) {
        switch (c) {
        case 'r': removable = TRUE; break;
        case 'e': eject = TRUE; break;
        default:
            sy_usage();
            return 2;
        }
    }
    if (nb_is_win9x()) {
        /* Windows 9x writes its cache in the background. There is no
         * volume handle to flush. */
        printf("Windows 9x writes the disk cache by itself. Nothing to do.\n");
        return 0;
    }
    if (st.index < argc) {
        for (i = st.index; i < argc; i++) {
            char letter = argv[i][0];
            if (letter >= 'a' && letter <= 'z')
                letter = (char)(letter - 'a' + 'A');
            if (letter < 'A' || letter > 'Z' || (argv[i][1] != '\0' && argv[i][1] != ':')) {
                fprintf(stderr, "sync: %s: not a drive letter\n", argv[i]);
                failures++;
                continue;
            }
            if (!sy_flush(letter, eject))
                failures++;
        }
    } else {
        DWORD drives = GetLogicalDrives();
        for (i = 0; i < 26; i++) {
            char root[4] = {(char)('A' + i), ':', '\\', '\0'};
            UINT type;
            if (!(drives & (1UL << i)))
                continue;
            type = GetDriveTypeA(root);
            if (type == DRIVE_FIXED || (removable && type == DRIVE_REMOVABLE)) {
                if (!sy_flush((char)('A' + i), eject && type == DRIVE_REMOVABLE))
                    failures++;
            }
        }
    }
    return failures ? 1 : 0;
}
