/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * ntfsinfo.cpp - The "ntfsinfo" applet. Shows the layout data of an
 * NTFS volume.
 *
 * The functions are the same as those of NTFSInfo.
 *
 * Usage: ntfsinfo drive
 *
 * The data comes from FSCTL_GET_NTFS_VOLUME_DATA. The applet must run
 * as an administrator to open the volume.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbutil.h"

#define NI_GET_NTFS_DATA 0x00090064UL /* FSCTL_GET_NTFS_VOLUME_DATA */

/* NTFS_VOLUME_DATA_BUFFER, followed by NTFS_EXTENDED_VOLUME_DATA. */
struct ni_data {
    LONGLONG serial;
    LONGLONG sectors;
    LONGLONG clusters;
    LONGLONG free_clusters;
    LONGLONG reserved;
    DWORD bytes_per_sector;
    DWORD bytes_per_cluster;
    DWORD bytes_per_record;
    DWORD clusters_per_record;
    LONGLONG mft_valid_length;
    LONGLONG mft_start;
    LONGLONG mft2_start;
    LONGLONG mft_zone_start;
    LONGLONG mft_zone_end;
    DWORD ext_size;    /* NTFS_EXTENDED_VOLUME_DATA: ByteCount. */
    WORD major;        /* MajorVersion. */
    WORD minor;        /* MinorVersion. */
};

/*
 * Writes one line "label: value" with value as a decimal number.
 */
static void ni_num(const char *label, LONGLONG v)
{
    char buf[32];
    printf("%-26s: %s\n", label, nb_format_u64((ULONGLONG)v, buf, TRUE));
}

/*
 * Writes one line "label: size" with a number of bytes in MB.
 */
static void ni_mb(const char *label, LONGLONG bytes)
{
    char buf[32];
    printf("%-26s: %s MB\n", label, nb_format_u64((ULONGLONG)bytes / (1024 * 1024), buf, TRUE));
}

/*
 * Entry function of the "ntfsinfo" applet.
 */
int nb_applet_ntfsinfo(int argc, char **argv)
{
    char root[8], vol[8], fs[32] = "", label[64] = "";
    struct ni_data d;
    DWORD got = 0, serial = 0, maxlen, flags;
    HANDLE h;
    char letter;

    if (argc != 2 || !((argv[1][0] | 0x20) >= 'a' && (argv[1][0] | 0x20) <= 'z') ||
        (argv[1][1] != '\0' && (argv[1][1] != ':' || (argv[1][2] != '\0' && argv[1][2] != '\\')))) {
        fprintf(stderr, "Usage: ntfsinfo drive\n  For example: ntfsinfo c\n");
        return 2;
    }
    letter = (char)(argv[1][0] & ~0x20);
    wsprintfA(root, "%c:\\", letter);
    wsprintfA(vol, "\\\\.\\%c:", letter);
    if (GetVolumeInformationA(root, label, sizeof label, &serial, &maxlen, &flags, fs, sizeof fs) &&
        lstrcmpiA(fs, "NTFS") != 0) {
        fprintf(stderr, "ntfsinfo: volume %c: is %s, not NTFS\n", letter, fs);
        return 1;
    }
    h = CreateFileA(vol, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0,
                    NULL);
    if (h == INVALID_HANDLE_VALUE) {
        nb_win_error("ntfsinfo", vol, GetLastError());
        return 1;
    }
    memset(&d, 0, sizeof d);
    if (!DeviceIoControl(h, NI_GET_NTFS_DATA, NULL, 0, &d, sizeof d, &got, NULL)) {
        nb_win_error("ntfsinfo", vol, GetLastError());
        CloseHandle(h);
        return 1;
    }
    CloseHandle(h);

    printf("NTFS information for %c:\n\n", letter);
    printf("Volume label: %s\n", label);
    printf("Volume serial number: %08lX%08lX\n", (unsigned long)(d.serial >> 32),
           (unsigned long)d.serial);
    if (got >= sizeof d && d.ext_size >= 8)
        printf("NTFS version: %u.%u\n", d.major, d.minor);
    printf("\nVolume size\n-----------\n");
    ni_mb("Volume size", d.clusters * (LONGLONG)d.bytes_per_cluster);
    ni_num("Total sectors", d.sectors);
    ni_num("Total clusters", d.clusters);
    ni_num("Free clusters", d.free_clusters);
    ni_mb("Free space", d.free_clusters * (LONGLONG)d.bytes_per_cluster);
    ni_num("Reserved clusters", d.reserved);
    printf("\nAllocation size\n---------------\n");
    ni_num("Bytes per sector", d.bytes_per_sector);
    ni_num("Bytes per cluster", d.bytes_per_cluster);
    ni_num("Bytes per MFT record", d.bytes_per_record);
    ni_num("Clusters per MFT record", d.clusters_per_record);
    printf("\nMFT information\n---------------\n");
    ni_mb("MFT size", d.mft_valid_length);
    ni_num("MFT start cluster", d.mft_start);
    ni_num("MFT zone clusters", d.mft_zone_end - d.mft_zone_start);
    ni_num("MFT zone start", d.mft_zone_start);
    ni_num("MFT mirror start", d.mft2_start);
    return 0;
}
