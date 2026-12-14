/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * drives.cpp - The "drives" applet. Shows the drive letters with their
 * type, label, file system, serial number, size and free space.
 *
 * The functions are the same as those of the drive list of
 * DriveLetterView and the "Drives" view of DiskView.
 *
 * Usage: drives [-a] [-c]
 *   -a  Also read the floppy drives A: and B:. Without -a, the applet
 *       does not read them, because this is slow and noisy.
 *   -c  Write CSV.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbutil.h"

typedef BOOL(WINAPI *dr_free_fn)(LPCSTR, PULARGE_INTEGER, PULARGE_INTEGER, PULARGE_INTEGER);

/*
 * Returns the name of a drive type from GetDriveTypeA.
 */
static const char *dr_type(UINT type)
{
    switch (type) {
    case DRIVE_REMOVABLE:
        return "Removable";
    case DRIVE_FIXED:
        return "Fixed";
    case DRIVE_REMOTE:
        return "Network";
    case DRIVE_CDROM:
        return "CD-ROM";
    case DRIVE_RAMDISK:
        return "RAM disk";
    default:
        return "Unknown";
    }
}

/*
 * Gets the size and the free space of the drive root. Uses
 * GetDiskFreeSpaceExA if Windows has it (95 OSR2 and later), which
 * knows drives larger than 2 GB. Returns FALSE on failure.
 */
static BOOL dr_space(const char *root, ULONGLONG *size, ULONGLONG *free_bytes)
{
    dr_free_fn ex = (dr_free_fn)(void *)nb_proc("kernel32.dll", "GetDiskFreeSpaceExA");
    ULARGE_INTEGER avail, total, total_free;
    DWORD spc, bps, nfree, ntotal;

    if (ex != NULL && ex(root, &avail, &total, &total_free)) {
        *size = total.QuadPart;
        *free_bytes = total_free.QuadPart;
        return TRUE;
    }
    if (!GetDiskFreeSpaceA(root, &spc, &bps, &nfree, &ntotal))
        return FALSE;
    *size = (ULONGLONG)ntotal * spc * bps;
    *free_bytes = (ULONGLONG)nfree * spc * bps;
    return TRUE;
}

/*
 * Entry function of the "drives" applet.
 */
int nb_applet_drives(int argc, char **argv)
{
    struct nb_getopt go;
    BOOL csv = FALSE, floppy = FALSE, bad = FALSE;
    DWORD mask;
    UINT old_mode;
    int c, i;

    memset(&go, 0, sizeof go);
    while ((c = nb_getopt(argc, argv, "ac", &go)) != -1) {
        if (c == 'a')
            floppy = TRUE;
        else if (c == 'c')
            csv = TRUE;
        else
            bad = TRUE;
    }
    if (bad || go.index < argc) {
        fprintf(stderr, "Usage: drives [-a] [-c]\n"
                        "  -a  Also read the floppy drives A: and B:.\n"
                        "  -c  Write CSV.\n");
        return 2;
    }

    /* Do not show "There is no disk in the drive" messages. */
    old_mode = SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOOPENFILEERRORBOX);
    if (csv)
        printf("\"Drive\",\"Type\",\"Label\",\"File system\",\"Serial\",\"Size\",\"Free\","
               "\"Free %%\",\"Device\"\n");
    else
        printf("%-5s %-9s %-16s %-7s %-9s %16s %16s %6s  %s\n", "Drive", "Type", "Label",
               "FS", "Serial", "Size", "Free", "Free%", "Device");
    mask = GetLogicalDrives();
    for (i = 0; i < 26; i++) {
        char root[4] = {(char)('A' + i), ':', '\\', '\0'};
        char dev[3] = {(char)('A' + i), ':', '\0'};
        char label[MAX_PATH] = "", fs[32] = "", serial[16] = "", device[MAX_PATH] = "";
        char size_text[32] = "", free_text[32] = "", pct[16] = "";
        DWORD sn = 0, maxlen, flags;
        ULONGLONG size = 0, free_bytes = 0;
        UINT type;

        if ((mask & (1UL << i)) == 0)
            continue;
        type = GetDriveTypeA(root);
        if (type == DRIVE_NO_ROOT_DIR)
            continue;
        if (!(type == DRIVE_REMOVABLE && i < 2 && !floppy)) {
            if (GetVolumeInformationA(root, label, sizeof label, &sn, &maxlen, &flags, fs,
                                      sizeof fs))
                sprintf(serial, "%04lX-%04lX", (unsigned long)(sn >> 16),
                        (unsigned long)(sn & 0xFFFF));
            if (dr_space(root, &size, &free_bytes)) {
                nb_format_u64(size, size_text, !csv);
                nb_format_u64(free_bytes, free_text, !csv);
                if (size > 0)
                    sprintf(pct, "%.1f", (double)free_bytes * 100.0 / (double)size);
            }
        }
        if (!nb_is_win9x() && QueryDosDeviceA(dev, device, sizeof device) == 0)
            device[0] = '\0';
        if (csv) {
            nb_csv_field(dev, FALSE);
            nb_csv_field(dr_type(type), FALSE);
            nb_csv_field(label, FALSE);
            nb_csv_field(fs, FALSE);
            nb_csv_field(serial, FALSE);
            nb_csv_field(size_text, FALSE);
            nb_csv_field(free_text, FALSE);
            nb_csv_field(pct, FALSE);
            nb_csv_field(device, TRUE);
        } else {
            printf("%-5s %-9s %-16.16s %-7s %-9s %16s %16s %6s  %s\n", dev, dr_type(type),
                   label, fs, serial, size_text, free_text, pct, device);
        }
    }
    SetErrorMode(old_mode);
    return 0;
}
