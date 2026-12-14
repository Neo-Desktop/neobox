/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * volumeid.cpp - The "volumeid" applet. Shows the serial numbers of the
 * volumes, or changes the serial number of a FAT or NTFS volume.
 *
 * The functions are the same as those of VolumeID.
 *
 * Usage: volumeid [-c]
 *        volumeid drive: xxxx-xxxx
 *   (none)  Show each volume: the drive, the label, the file system and
 *           the serial number.
 *   -c      Write CSV.
 *   drive: xxxx-xxxx
 *           Write the new serial number into the boot sector of the
 *           volume. This needs an administrator and the NT family. The
 *           applet changes FAT12, FAT16, FAT32 and NTFS volumes. For
 *           NTFS, it changes the low 32 bits of the 64-bit serial number.
 *
 * If the applet cannot lock the volume, Windows shows the new serial
 * number after the next restart.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbutil.h"

#define VI_IOCTL_GEOMETRY 0x00070000UL /* IOCTL_DISK_GET_DRIVE_GEOMETRY */
#define VI_FSCTL_LOCK 0x00090018UL     /* FSCTL_LOCK_VOLUME */
#define VI_FSCTL_UNLOCK 0x0009001CUL   /* FSCTL_UNLOCK_VOLUME */
#define VI_FSCTL_DISMOUNT 0x00090020UL /* FSCTL_DISMOUNT_VOLUME */
#define VI_MAX_SECTOR 4096

/*
 * Shows the serial numbers of all volumes. Returns the exit code.
 */
static int vi_list(BOOL csv)
{
    DWORD drives = GetLogicalDrives();
    int i;

    if (csv)
        printf("\"Drive\",\"Label\",\"File System\",\"Serial\"\n");
    else
        printf("%-6s %-24s %-10s %s\n", "Drive", "Label", "FS", "Serial");
    for (i = 0; i < 26; i++) {
        char root[4], label[MAX_PATH], fs[32], drive[3], serialtext[16];
        DWORD serial = 0, maxlen, flags;
        UINT type;

        if (!(drives & (1UL << i)))
            continue;
        sprintf(root, "%c:\\", 'A' + i);
        sprintf(drive, "%c:", 'A' + i);
        type = GetDriveTypeA(root);
        /* Do not touch empty floppy drives; this can be slow. */
        if (i < 2 && type == DRIVE_REMOVABLE)
            continue;
        label[0] = fs[0] = '\0';
        if (!GetVolumeInformationA(root, label, sizeof label, &serial, &maxlen, &flags, fs,
                                   sizeof fs))
            continue;
        sprintf(serialtext, "%04lX-%04lX", (serial >> 16) & 0xFFFF, serial & 0xFFFF);
        if (csv) {
            nb_csv_field(drive, FALSE);
            nb_csv_field(label, FALSE);
            nb_csv_field(fs, FALSE);
            nb_csv_field(serialtext, TRUE);
        } else {
            printf("%-6s %-24s %-10s %s\n", drive, label, fs, serialtext);
        }
    }
    return 0;
}

/*
 * Converts the text "xxxx-xxxx" (or "xxxxxxxx") into a serial number.
 * Returns TRUE if the text has 8 hexadecimal digits.
 */
static BOOL vi_parse_serial(const char *text, DWORD *out)
{
    DWORD v = 0;
    int digits = 0;
    const char *p;

    for (p = text; *p; p++) {
        int d;
        if (*p >= '0' && *p <= '9')
            d = *p - '0';
        else if (*p >= 'a' && *p <= 'f')
            d = *p - 'a' + 10;
        else if (*p >= 'A' && *p <= 'F')
            d = *p - 'A' + 10;
        else if (*p == '-' && digits == 4)
            continue;
        else
            return FALSE;
        if (++digits > 8)
            return FALSE;
        v = (v << 4) | (DWORD)d;
    }
    *out = v;
    return digits == 8;
}

/*
 * Reads (write is FALSE) or writes (write is TRUE) one sector at the
 * sector number sector. Returns TRUE on success.
 */
static BOOL vi_sector(HANDLE h, DWORD sector, DWORD size, BYTE *buf, BOOL write)
{
    LONG high = 0;
    DWORD done = 0, low;

    low = SetFilePointer(h, (LONG)(sector * size), &high, FILE_BEGIN);
    if (low == INVALID_SET_FILE_POINTER && GetLastError() != NO_ERROR)
        return FALSE;
    if (write)
        return WriteFile(h, buf, size, &done, NULL) && done == size;
    return ReadFile(h, buf, size, &done, NULL) && done == size;
}

/*
 * Finds the offset of the serial number in the boot sector boot.
 * Writes the name of the file system into fs. Returns 0 if the applet
 * cannot change this file system.
 */
static DWORD vi_serial_offset(const BYTE *boot, const char **fs)
{
    if (memcmp(boot + 3, "NTFS    ", 8) == 0) {
        *fs = "NTFS";
        return 0x48;
    }
    if (memcmp(boot + 3, "EXFAT   ", 8) == 0) {
        *fs = "exFAT";
        return 0; /* The boot region has a checksum. */
    }
    if (memcmp(boot + 0x52, "FAT32   ", 8) == 0 && boot[0x42] == 0x29) {
        *fs = "FAT32";
        return 0x43;
    }
    if (memcmp(boot + 0x36, "FAT", 3) == 0 && boot[0x26] == 0x29) {
        *fs = "FAT";
        return 0x27;
    }
    *fs = "unknown";
    return 0;
}

/*
 * Writes the serial number serial into the boot sector of the volume
 * on the drive letter letter. Returns the exit code.
 */
static int vi_set(char letter, DWORD serial)
{
    char path[8];
    HANDLE h;
    DISK_GEOMETRY geo;
    DWORD size = 512, got, offset;
    BYTE *boot;
    const char *fs;
    BOOL locked;
    int rc = 1;

    if (nb_is_win9x()) {
        fprintf(stderr, "volumeid: this Windows cannot change a serial number; "
                        "use the NT family\n");
        return 1;
    }
    sprintf(path, "\\\\.\\%c:", letter);
    h = CreateFileA(path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                    OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        DWORD err = GetLastError();
        if (err == ERROR_ACCESS_DENIED)
            fprintf(stderr, "volumeid: %c: access denied (run as administrator)\n", letter);
        else
            nb_win_error("volumeid", "cannot open the volume", err);
        return 1;
    }
    if (DeviceIoControl(h, VI_IOCTL_GEOMETRY, NULL, 0, &geo, sizeof geo, &got, NULL) &&
        geo.BytesPerSector >= 512 && geo.BytesPerSector <= VI_MAX_SECTOR)
        size = geo.BytesPerSector;
    /* VirtualAlloc gives memory aligned for unbuffered device access. */
    boot = (BYTE *)VirtualAlloc(NULL, VI_MAX_SECTOR, MEM_COMMIT, PAGE_READWRITE);
    if (boot == NULL) {
        fprintf(stderr, "volumeid: not sufficient memory\n");
        CloseHandle(h);
        return 1;
    }
    if (!vi_sector(h, 0, size, boot, FALSE)) {
        nb_win_error("volumeid", "cannot read the boot sector", GetLastError());
        goto done;
    }
    offset = vi_serial_offset(boot, &fs);
    if (offset == 0) {
        fprintf(stderr, "volumeid: %c: the applet cannot change a %s volume\n", letter, fs);
        goto done;
    }
    locked = DeviceIoControl(h, VI_FSCTL_LOCK, NULL, 0, NULL, 0, &got, NULL);
    memcpy(boot + offset, &serial, 4);
    if (!vi_sector(h, 0, size, boot, TRUE)) {
        nb_win_error("volumeid", "cannot write the boot sector", GetLastError());
        if (locked)
            DeviceIoControl(h, VI_FSCTL_UNLOCK, NULL, 0, NULL, 0, &got, NULL);
        goto done;
    }
    /* FAT32 has a copy of the boot sector. Change the copy also. */
    if (strcmp(fs, "FAT32") == 0) {
        WORD backup = (WORD)(boot[0x32] | (boot[0x33] << 8));
        if (backup != 0 && backup != 0xFFFF && vi_sector(h, backup, size, boot, FALSE) &&
            memcmp(boot + 0x52, "FAT32   ", 8) == 0) {
            memcpy(boot + offset, &serial, 4);
            if (!vi_sector(h, backup, size, boot, TRUE))
                fprintf(stderr, "volumeid: cannot change the copy of the boot sector\n");
        }
    }
    if (locked) {
        DeviceIoControl(h, VI_FSCTL_DISMOUNT, NULL, 0, NULL, 0, &got, NULL);
        DeviceIoControl(h, VI_FSCTL_UNLOCK, NULL, 0, NULL, 0, &got, NULL);
    }
    printf("Volume ID for drive %c: changed to %04lX-%04lX\n", letter, (serial >> 16) & 0xFFFF,
           serial & 0xFFFF);
    if (!locked)
        printf("The volume is in use. Windows shows the new ID after a restart.\n");
    rc = 0;
done:
    VirtualFree(boot, 0, MEM_RELEASE);
    CloseHandle(h);
    return rc;
}

/*
 * Entry function of the "volumeid" applet.
 */
int nb_applet_volumeid(int argc, char **argv)
{
    struct nb_getopt go;
    BOOL csv = FALSE, bad = FALSE;
    DWORD serial;
    int c;

    memset(&go, 0, sizeof go);
    while ((c = nb_getopt(argc, argv, "c", &go)) != -1) {
        if (c == 'c')
            csv = TRUE;
        else
            bad = TRUE;
    }
    if (!bad && go.index == argc)
        return vi_list(csv);
    if (!bad && !csv && go.index + 2 == argc) {
        const char *d = argv[go.index];
        char letter = (char)(d[0] & ~0x20);
        if (letter >= 'A' && letter <= 'Z' && d[1] == ':' &&
            (d[2] == '\0' || (d[2] == '\\' && d[3] == '\0')) &&
            vi_parse_serial(argv[go.index + 1], &serial))
            return vi_set(letter, serial);
    }
    fprintf(stderr, "Usage: volumeid [-c]\n"
                    "       volumeid drive: xxxx-xxxx\n"
                    "  -c  Write CSV.\n");
    return 2;
}
