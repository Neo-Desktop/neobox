/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * lsblk.cpp - The "lsblk" applet. Shows the disks, their partitions and
 * the volumes on them as a tree, as lsblk does on Linux.
 *
 * Usage: lsblk [-b] [-c]
 *   -b  Show the sizes in bytes.
 *   -c  Write CSV.
 *
 * The columns are the name, the size, the type (disk or part), the
 * partition style or type, the file system, the drive letter, the label
 * and the model. The applet operates on Windows XP and later
 * (IOCTL_DISK_GET_DRIVE_LAYOUT_EX). It does not need an administrator.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>
#include <winioctl.h>

#include "../applet.h"
#include "../lib/nbutil.h"

#define LB_MAX_DISKS 32
#define LB_MAX_PARTS 128

/* A volume with a drive letter and the place where it starts. */
struct lb_volume {
    char letter;
    DWORD disk;
    LONGLONG offset;
    char fs[32], label[64];
};

/* The volumes and the settings. */
static struct {
    struct lb_volume vols[26];
    int nvols;
    BOOL bytes, csv;
} lb;

/*
 * Writes a size as "931.5G" (or in bytes with -b) into buf.
 */
static void lb_size(ULONGLONG v, char *buf)
{
    static const char units[] = "BKMGTP";
    int u = 0;
    ULONGLONG tenths;

    if (lb.bytes) {
        nb_format_u64(v, buf, FALSE);
        return;
    }
    tenths = v * 10;
    while (tenths >= 10240 && u < 5) {
        tenths /= 1024;
        u++;
    }
    if (tenths % 10 == 0 || u == 0)
        sprintf(buf, "%lu%c", (unsigned long)(tenths / 10), units[u]);
    else
        sprintf(buf, "%lu.%lu%c", (unsigned long)(tenths / 10), (unsigned long)(tenths % 10),
                units[u]);
}

/*
 * Finds the disk and the start offset of each volume with a drive
 * letter.
 */
static void lb_read_volumes(void)
{
    DWORD drives = GetLogicalDrives();
    int i;

    for (i = 2; i < 26; i++) {
        char path[8], root[4];
        HANDLE h;
        BYTE buf[1024];
        VOLUME_DISK_EXTENTS *ext = (VOLUME_DISK_EXTENTS *)buf;
        DWORD got;
        struct lb_volume *v;

        if (!(drives & (1UL << i)))
            continue;
        sprintf(path, "\\\\.\\%c:", 'A' + i);
        h = CreateFileA(path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0,
                        NULL);
        if (h == INVALID_HANDLE_VALUE)
            continue;
        if (DeviceIoControl(h, IOCTL_VOLUME_GET_VOLUME_DISK_EXTENTS, NULL, 0, buf, sizeof buf,
                            &got, NULL) &&
            ext->NumberOfDiskExtents >= 1) {
            v = &lb.vols[lb.nvols++];
            memset(v, 0, sizeof *v);
            v->letter = (char)('A' + i);
            v->disk = ext->Extents[0].DiskNumber;
            v->offset = ext->Extents[0].StartingOffset.QuadPart;
            sprintf(root, "%c:\\", 'A' + i);
            GetVolumeInformationA(root, v->label, sizeof v->label, NULL, NULL, NULL, v->fs,
                                  sizeof v->fs);
        }
        CloseHandle(h);
    }
}

/*
 * Finds the volume that starts at offset on disk. Returns NULL if no
 * volume with a drive letter starts there.
 */
static const struct lb_volume *lb_find_volume(DWORD disk, LONGLONG offset)
{
    int i;

    for (i = 0; i < lb.nvols; i++)
        if (lb.vols[i].disk == disk && lb.vols[i].offset == offset)
            return &lb.vols[i];
    return NULL;
}

/*
 * Writes one row of the table.
 */
static void lb_row(const char *name, const char *size, const char *type, const char *ptype,
                   const char *fs, const char *mount, const char *label, const char *model)
{
    if (lb.csv) {
        nb_csv_field(name, FALSE);
        nb_csv_field(size, FALSE);
        nb_csv_field(type, FALSE);
        nb_csv_field(ptype, FALSE);
        nb_csv_field(fs, FALSE);
        nb_csv_field(mount, FALSE);
        nb_csv_field(label, FALSE);
        nb_csv_field(model, TRUE);
    } else {
        printf("%-16s %9s %-5s %-14s %-7s %-6s %-16.16s %s\n", name, size, type, ptype, fs,
               mount, label, model);
    }
}

/*
 * Returns a short name for a GPT partition type GUID, or "gpt".
 */
static const char *lb_gpt_type(const GUID *g)
{
    /* The first DWORD is enough to tell the usual types apart. */
    switch (g->Data1) {
    case 0xC12A7328UL: return "EFI system";
    case 0xE3C9E316UL: return "MS reserved";
    case 0xEBD0A0A2UL: return "basic data";
    case 0xDE94BBA4UL: return "MS recovery";
    case 0x0FC63DAFUL: return "Linux";
    case 0x0657FD6DUL: return "Linux swap";
    case 0x5808C8AAUL: return "LDM metadata";
    case 0xAF9B60A0UL: return "LDM data";
    default: return "gpt";
    }
}

/*
 * Returns a short name for an MBR partition type byte.
 */
static const char *lb_mbr_type(BYTE t)
{
    switch (t) {
    case 0x01: case 0x04: case 0x06: case 0x0E: return "FAT";
    case 0x07: return "NTFS/exFAT";
    case 0x0B: case 0x0C: return "FAT32";
    case 0x05: case 0x0F: return "extended";
    case 0x27: return "recovery";
    case 0x42: return "LDM";
    case 0x82: return "Linux swap";
    case 0x83: return "Linux";
    case 0xEE: return "GPT protective";
    case 0xEF: return "EFI";
    default: return "mbr";
    }
}

/*
 * Shows one disk and its partitions. Returns FALSE if the disk does
 * not exist.
 */
static BOOL lb_disk(DWORD n)
{
    char path[32], name[24], size[32], model[128], ptext[32];
    HANDLE h;
    BYTE buf[sizeof(DRIVE_LAYOUT_INFORMATION_EX) + LB_MAX_PARTS * sizeof(PARTITION_INFORMATION_EX)];
    DRIVE_LAYOUT_INFORMATION_EX *lay = (DRIVE_LAYOUT_INFORMATION_EX *)buf;
    GET_LENGTH_INFORMATION len;
    STORAGE_PROPERTY_QUERY q;
    BYTE desc[1024];
    STORAGE_DEVICE_DESCRIPTOR *sd = (STORAGE_DEVICE_DESCRIPTOR *)desc;
    DWORD got, i, shown = 0, count = 0;

    sprintf(path, "\\\\.\\PhysicalDrive%lu", (unsigned long)n);
    h = CreateFileA(path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE)
        return FALSE;
    len.Length.QuadPart = 0;
    DeviceIoControl(h, IOCTL_DISK_GET_LENGTH_INFO, NULL, 0, &len, sizeof len, &got, NULL);
    model[0] = '\0';
    memset(&q, 0, sizeof q);
    q.PropertyId = StorageDeviceProperty;
    q.QueryType = PropertyStandardQuery;
    memset(desc, 0, sizeof desc);
    if (DeviceIoControl(h, IOCTL_STORAGE_QUERY_PROPERTY, &q, sizeof q, desc, sizeof desc, &got,
                        NULL)) {
        if (sd->VendorIdOffset && sd->VendorIdOffset < sizeof desc)
            lstrcpynA(model, (const char *)desc + sd->VendorIdOffset, 40);
        if (sd->ProductIdOffset && sd->ProductIdOffset < sizeof desc) {
            size_t ml = strlen(model);
            if (ml && model[ml - 1] != ' ')
                lstrcatA(model, " ");
            lstrcpynA(model + strlen(model), (const char *)desc + sd->ProductIdOffset, 60);
        }
    }
    {
        /* Remove spaces at the end of the vendor and product text. */
        size_t ml = strlen(model);
        while (ml > 0 && model[ml - 1] == ' ')
            model[--ml] = '\0';
    }
    sprintf(name, "disk%lu", (unsigned long)n);
    lb_size((ULONGLONG)len.Length.QuadPart, size);
    ptext[0] = '\0';
    if (DeviceIoControl(h, IOCTL_DISK_GET_DRIVE_LAYOUT_EX, NULL, 0, buf, sizeof buf, &got,
                        NULL)) {
        lstrcpyA(ptext, lay->PartitionStyle == PARTITION_STYLE_GPT
                            ? "gpt"
                            : (lay->PartitionStyle == PARTITION_STYLE_MBR ? "mbr" : "raw"));
        count = lay->PartitionCount;
    }
    lb_row(name, size, "disk", ptext, "", "", "", model);
    /* Count the real partitions first, for the tree lines. */
    for (i = 0; i < count; i++) {
        const PARTITION_INFORMATION_EX *p = &lay->PartitionEntry[i];
        if (p->PartitionLength.QuadPart > 0 &&
            !(p->PartitionStyle == PARTITION_STYLE_MBR && p->Mbr.PartitionType == 0))
            shown++;
    }
    for (i = 0; i < count; i++) {
        const PARTITION_INFORMATION_EX *p = &lay->PartitionEntry[i];
        const struct lb_volume *v;
        char pname[32], mount[8];
        const char *type;

        if (p->PartitionLength.QuadPart <= 0 ||
            (p->PartitionStyle == PARTITION_STYLE_MBR && p->Mbr.PartitionType == 0))
            continue;
        shown--;
        if (lb.csv)
            sprintf(pname, "disk%lup%lu", (unsigned long)n, (unsigned long)p->PartitionNumber);
        else
            sprintf(pname, "%s disk%lup%lu", shown == 0 ? "`-" : "|-", (unsigned long)n,
                    (unsigned long)p->PartitionNumber);
        lb_size((ULONGLONG)p->PartitionLength.QuadPart, size);
        type = p->PartitionStyle == PARTITION_STYLE_GPT ? lb_gpt_type(&p->Gpt.PartitionType)
                                                        : lb_mbr_type(p->Mbr.PartitionType);
        v = lb_find_volume(n, p->StartingOffset.QuadPart);
        mount[0] = '\0';
        if (v != NULL)
            sprintf(mount, "%c:", v->letter);
        lb_row(pname, size, "part", type, v ? v->fs : "", mount, v ? v->label : "", "");
    }
    CloseHandle(h);
    return TRUE;
}

/*
 * Entry function of the "lsblk" applet.
 */
int nb_applet_lsblk(int argc, char **argv)
{
    struct nb_getopt go;
    BOOL bad = FALSE;
    DWORD n;
    int c, disks = 0;

    memset(&go, 0, sizeof go);
    memset(&lb, 0, sizeof lb);
    while ((c = nb_getopt(argc, argv, "bc", &go)) != -1) {
        if (c == 'b')
            lb.bytes = TRUE;
        else if (c == 'c')
            lb.csv = TRUE;
        else
            bad = TRUE;
    }
    if (bad || go.index < argc) {
        fprintf(stderr, "Usage: lsblk [-b] [-c]\n");
        return 2;
    }
    if (nb_is_win9x()) {
        fprintf(stderr, "lsblk: this applet needs Windows XP or later\n");
        return 1;
    }
    lb_read_volumes();
    if (lb.csv)
        printf("\"Name\",\"Size\",\"Type\",\"Partition Type\",\"FS\",\"Mount\",\"Label\","
               "\"Model\"\n");
    else
        printf("%-16s %9s %-5s %-14s %-7s %-6s %-16s %s\n", "NAME", "SIZE", "TYPE", "PTTYPE",
               "FSTYPE", "MOUNT", "LABEL", "MODEL");
    for (n = 0; n < LB_MAX_DISKS; n++)
        if (lb_disk(n))
            disks++;
    if (disks == 0) {
        fprintf(stderr, "lsblk: no disk found\n");
        return 1;
    }
    return 0;
}
