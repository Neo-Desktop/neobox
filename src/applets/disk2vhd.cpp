/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * disk2vhd.cpp - The "disk2vhd" applet. Copies a disk or a volume into
 * a VHD file that Hyper-V, Virtual PC, VirtualBox and Windows (Disk
 * Management) can open.
 *
 * The functions are the same as those of Disk2vhd, without the VSS
 * snapshot.
 *
 * Usage: disk2vhd [-f] [-o] [-q] source file.vhd
 *   -f  Make a fixed VHD (all space in the file). The default is a
 *       dynamic VHD, which does not store empty 2 MB blocks.
 *   -o  Replace the file if it exists.
 *   -q  Do not show the progress.
 *   source  A disk (/dev/sda or \\.\PhysicalDrive0), a volume (C: or
 *           \\.\C:), a shadow copy
 *           (\\?\GLOBALROOT\Device\HarddiskVolumeShadowCopy1) or a
 *           disk image file.
 *
 * For a volume, the VHD gets a partition table (MBR) with one
 * partition that starts at 2 MB. To read disks and volumes, the applet
 * must run as an administrator. The copy of a volume that programs
 * change during the copy is not consistent: copy a shadow copy (make
 * one with "vssadmin create shadow" or "wmic shadowcopy call create")
 * or a volume that is not in use.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbdev.h"
#include "../lib/nbutil.h"

#define DV_BLOCK (2UL * 1024UL * 1024UL)
#define DV_PREFIX DV_BLOCK /* The partition of a volume starts at 2 MB. */
#define DV_MAX_SIZE (2040ULL * 1024ULL * 1024ULL * 1024ULL)

/* The state of one copy. */
static struct {
    struct nb_dev src;
    BOOL volume;         /* Add an MBR in front of the source. */
    BYTE mbr[512];
    ULONGLONG src_size;  /* Bytes of the source. */
    ULONGLONG disk_size; /* Bytes of the virtual disk. */
    HANDLE out;
    BYTE *buf;           /* One block, aligned for raw devices. */
    BOOL quiet;
} dv;

/*
 * Writes v into p as a big-endian number of n bytes.
 */
static void dv_be(BYTE *p, ULONGLONG v, int n)
{
    int i;
    for (i = n - 1; i >= 0; i--) {
        p[i] = (BYTE)v;
        v >>= 8;
    }
}

/*
 * Returns the one's complement of the sum of the bytes (the VHD
 * checksum).
 */
static DWORD dv_checksum(const BYTE *p, int n)
{
    DWORD sum = 0;
    int i;
    for (i = 0; i < n; i++)
        sum += p[i];
    return ~sum;
}

/*
 * Calculates the CHS geometry of the VHD specification for a disk of
 * "sectors" sectors. Writes cylinders (2 bytes), heads and sectors per
 * track into p.
 */
static void dv_geometry(ULONGLONG sectors, BYTE *p)
{
    ULONGLONG cyl_heads;
    DWORD spt, heads;

    if (sectors > 65535ULL * 16 * 255)
        sectors = 65535ULL * 16 * 255;
    if (sectors >= 65535ULL * 16 * 63) {
        spt = 255;
        heads = 16;
        cyl_heads = sectors / spt;
    } else {
        spt = 17;
        cyl_heads = sectors / spt;
        heads = (DWORD)((cyl_heads + 1023) / 1024);
        if (heads < 4)
            heads = 4;
        if (cyl_heads >= heads * 1024ULL || heads > 16) {
            spt = 31;
            heads = 16;
            cyl_heads = sectors / spt;
        }
        if (cyl_heads >= heads * 1024ULL) {
            spt = 63;
            heads = 16;
            cyl_heads = sectors / spt;
        }
    }
    dv_be(p, cyl_heads / heads, 2);
    p[2] = (BYTE)heads;
    p[3] = (BYTE)spt;
}

/*
 * Makes the 512-byte VHD footer. dynamic selects the disk type.
 */
static void dv_footer(BYTE *f, BOOL dynamic)
{
    SYSTEMTIME st;
    FILETIME ft;
    ULONGLONG now, epoch2000 = 125911584000000000ULL; /* 2000-01-01 in 100 ns since 1601. */
    DWORD i;

    memset(f, 0, 512);
    memcpy(f, "conectix", 8);
    dv_be(f + 8, 2, 4);
    dv_be(f + 12, 0x00010000, 4);
    dv_be(f + 16, dynamic ? 512 : 0xFFFFFFFFFFFFFFFFULL, 8);
    GetSystemTime(&st);
    SystemTimeToFileTime(&st, &ft);
    now = ((ULONGLONG)ft.dwHighDateTime << 32) | ft.dwLowDateTime;
    dv_be(f + 24, (now - epoch2000) / 10000000ULL, 4);
    memcpy(f + 28, "nbox", 4);
    dv_be(f + 32, 0x00010000, 4);
    memcpy(f + 36, "Wi2k", 4);
    dv_be(f + 40, dv.disk_size, 8);
    dv_be(f + 48, dv.disk_size, 8);
    dv_geometry(dv.disk_size / 512, f + 56);
    dv_be(f + 60, dynamic ? 3 : 2, 4);
    for (i = 0; i < 16; i++)
        f[68 + i] = (BYTE)(GetTickCount() * 2654435761U >> (i % 4 * 8)) ^ (BYTE)(i * 37) ^ (BYTE)now;
    dv_be(f + 64, dv_checksum(f, 512), 4);
}

/*
 * Makes the partition table for a volume source. type is the partition
 * type byte.
 */
static void dv_make_mbr(BYTE type)
{
    ULONGLONG start = DV_PREFIX / 512, count = dv.src_size / 512;
    BYTE *e = dv.mbr + 446;

    memset(dv.mbr, 0, sizeof dv.mbr);
    e[0] = 0x00;
    e[1] = 0xFE; e[2] = 0xFF; e[3] = 0xFF; /* CHS start: use LBA. */
    e[4] = type;
    e[5] = 0xFE; e[6] = 0xFF; e[7] = 0xFF; /* CHS end: use LBA. */
    memcpy(e + 8, &start, 4);
    if (count > 0xFFFFFFFFULL)
        count = 0xFFFFFFFFULL;
    memcpy(e + 12, &count, 4);
    /* A disk signature, so that Windows can mount the disk. */
    dv.mbr[440] = (BYTE)GetTickCount();
    dv.mbr[441] = (BYTE)(GetTickCount() >> 8);
    dv.mbr[442] = 0x6E;
    dv.mbr[443] = 0x62;
    dv.mbr[510] = 0x55;
    dv.mbr[511] = 0xAA;
}

/*
 * Reads virtual disk block number "block" into dv.buf. The last block
 * gets zeros after the end of the source. Returns FALSE on a read
 * error.
 */
static BOOL dv_read_block(ULONGLONG block)
{
    ULONGLONG off = block * DV_BLOCK;
    DWORD filled = 0;

    memset(dv.buf, 0, DV_BLOCK);
    if (dv.volume) {
        if (off < DV_PREFIX) {
            memcpy(dv.buf, dv.mbr, 512);
            return TRUE;
        }
        off -= DV_PREFIX;
    }
    if (off >= dv.src_size)
        return TRUE;
    if (!nb_dev_seek(&dv.src, off, FALSE))
        return FALSE;
    while (filled < DV_BLOCK && off + filled < dv.src_size) {
        DWORD got = 0;
        if (!nb_dev_read(&dv.src, dv.buf + filled, DV_BLOCK - filled, &got))
            return FALSE;
        if (got == 0)
            break;
        filled += got;
    }
    return TRUE;
}

/*
 * Returns TRUE if all bytes of dv.buf are zero.
 */
static BOOL dv_zero_block(void)
{
    const ULONGLONG *p = (const ULONGLONG *)dv.buf;
    size_t i;
    for (i = 0; i < DV_BLOCK / sizeof *p; i++)
        if (p[i] != 0)
            return FALSE;
    return TRUE;
}

/*
 * Writes size bytes at the 64-bit offset of the output file. Returns
 * FALSE on an error.
 */
static BOOL dv_write_at(ULONGLONG offset, const void *data, DWORD size)
{
    LONG high = (LONG)(offset >> 32);
    DWORD done = 0;

    if (SetFilePointer(dv.out, (LONG)(DWORD)offset, &high, FILE_BEGIN) == 0xFFFFFFFF &&
        GetLastError() != NO_ERROR)
        return FALSE;
    return WriteFile(dv.out, data, size, &done, NULL) && done == size;
}

/*
 * Writes the progress line to standard error.
 */
static void dv_progress(ULONGLONG block, ULONGLONG blocks, DWORD *last)
{
    if (dv.quiet || GetTickCount() - *last < 1000)
        return;
    *last = GetTickCount();
    fprintf(stderr, "\rdisk2vhd: %lu%% ", (unsigned long)(block * 100 / blocks));
}

/*
 * Copies the virtual disk into the output file. Returns the exit code.
 */
static int dv_copy(BOOL dynamic)
{
    ULONGLONG blocks = (dv.disk_size + DV_BLOCK - 1) / DV_BLOCK, b, pos, stored = 0;
    DWORD bat_bytes = (DWORD)((blocks * 4 + 511) / 512 * 512), last = GetTickCount();
    BYTE footer[512], header[1024], bitmap[512];
    DWORD *bat = NULL;

    dv_footer(footer, dynamic);
    pos = 0;
    if (dynamic) {
        bat = (DWORD *)nb_alloc(bat_bytes);
        if (bat == NULL)
            return 1;
        memset(bat, 0xFF, bat_bytes);
        memset(header, 0, sizeof header);
        memcpy(header, "cxsparse", 8);
        dv_be(header + 8, 0xFFFFFFFFFFFFFFFFULL, 8);
        dv_be(header + 16, 1536, 8);
        dv_be(header + 24, 0x00010000, 4);
        dv_be(header + 28, blocks, 4);
        dv_be(header + 32, DV_BLOCK, 4);
        dv_be(header + 36, dv_checksum(header, 1024), 4);
        memset(bitmap, 0xFF, sizeof bitmap);
        if (!dv_write_at(0, footer, 512) || !dv_write_at(512, header, 1024))
            goto fail;
        pos = 1536 + bat_bytes;
    }
    for (b = 0; b < blocks; b++) {
        if (!dv_read_block(b)) {
            nb_win_error("disk2vhd", "cannot read the source", GetLastError());
            goto fail;
        }
        dv_progress(b, blocks, &last);
        if (dynamic) {
            if (dv_zero_block())
                continue;
            dv_be((BYTE *)&bat[b], pos / 512, 4);
            if (!dv_write_at(pos, bitmap, 512) || !dv_write_at(pos + 512, dv.buf, DV_BLOCK))
                goto fail;
            pos += 512 + DV_BLOCK;
            stored++;
        } else {
            DWORD n = (DWORD)(b + 1 == blocks ? dv.disk_size - b * DV_BLOCK : DV_BLOCK);
            if (!dv_write_at(pos, dv.buf, n))
                goto fail;
            pos += n;
        }
    }
    if (dynamic && !dv_write_at(1536, bat, bat_bytes))
        goto fail;
    if (!dv_write_at(pos, footer, 512))
        goto fail;
    SetEndOfFile(dv.out);
    nb_free(bat);
    if (!dv.quiet)
        fprintf(stderr, "\r");
    {
        char size[32], file[32];
        nb_format_u64(dv.disk_size, size, TRUE);
        nb_format_u64(pos + 512, file, TRUE);
        printf("disk2vhd: made a %s VHD of %s bytes (file %s bytes", dynamic ? "dynamic" : "fixed",
               size, file);
        if (dynamic)
            printf(", %lu of %lu blocks stored", (unsigned long)stored, (unsigned long)blocks);
        printf(")\n");
    }
    return 0;
fail:
    nb_win_error("disk2vhd", "cannot write the VHD file", GetLastError());
    nb_free(bat);
    return 1;
}

/*
 * Returns the MBR partition type for the file system of the volume
 * "X:".
 */
static BYTE dv_part_type(char letter)
{
    char root[4] = {letter, ':', '\\', '\0'}, fs[32] = "";

    GetVolumeInformationA(root, NULL, 0, NULL, NULL, NULL, fs, sizeof fs);
    if (lstrcmpiA(fs, "FAT32") == 0)
        return 0x0C;
    if (lstrcmpiA(fs, "FAT") == 0)
        return 0x06;
    return 0x07; /* NTFS, exFAT, ReFS. */
}

/*
 * Entry function of the "disk2vhd" applet.
 */
int nb_applet_disk2vhd(int argc, char **argv)
{
    BOOL fixed = FALSE, overwrite = FALSE;
    struct nb_getopt go;
    char source[MAX_PATH];
    const char *out;
    DWORD err;
    int c, rc;

    memset(&dv, 0, sizeof dv);
    memset(&go, 0, sizeof go);
    while ((c = nb_getopt(argc, argv, "foq", &go)) != -1) {
        if (c == 'f')
            fixed = TRUE;
        else if (c == 'o')
            overwrite = TRUE;
        else if (c == 'q')
            dv.quiet = TRUE;
        else {
            fprintf(stderr, "Usage: disk2vhd [-f] [-o] [-q] source file.vhd\n");
            return 2;
        }
    }
    if (go.index + 2 != argc) {
        fprintf(stderr, "Usage: disk2vhd [-f] [-o] [-q] source file.vhd\n");
        return 2;
    }
    /* "C:" means the volume, not the current folder of drive C. */
    if (lstrlenA(argv[go.index]) == 2 && argv[go.index][1] == ':')
        _snprintf(source, sizeof source, "\\\\.\\%s", argv[go.index]);
    else
        lstrcpynA(source, argv[go.index], sizeof source);
    source[sizeof source - 1] = '\0';
    out = argv[go.index + 1];
    err = nb_dev_open(source, FALSE, FALSE, &dv.src);
    if (err != NO_ERROR) {
        nb_win_error("disk2vhd", "cannot open the source", err);
        return 1;
    }
    dv.src_size = nb_dev_size(&dv.src) / 512 * 512;
    if (dv.src_size == 0) {
        fprintf(stderr, "disk2vhd: cannot get the size of the source\n");
        nb_dev_close(&dv.src);
        return 1;
    }
    dv.volume = dv.src.is_volume;
    if (dv.volume)
        dv_make_mbr(dv_part_type(dv.src.path[4]));
    dv.disk_size = dv.src_size + (dv.volume ? DV_PREFIX : 0);
    if (dv.disk_size > DV_MAX_SIZE) {
        fprintf(stderr, "disk2vhd: the source is larger than 2040 GB, the limit of VHD\n");
        nb_dev_close(&dv.src);
        return 1;
    }
    dv.out = CreateFileA(out, GENERIC_WRITE, 0, NULL, overwrite ? CREATE_ALWAYS : CREATE_NEW,
                         FILE_ATTRIBUTE_NORMAL, NULL);
    if (dv.out == INVALID_HANDLE_VALUE) {
        nb_win_error("disk2vhd", "cannot make the VHD file (use -o to replace it)",
                     GetLastError());
        nb_dev_close(&dv.src);
        return 1;
    }
    dv.buf = (BYTE *)VirtualAlloc(NULL, DV_BLOCK, MEM_COMMIT, PAGE_READWRITE);
    rc = dv.buf != NULL ? dv_copy(!fixed) : 1;
    if (dv.buf != NULL)
        VirtualFree(dv.buf, 0, MEM_RELEASE);
    CloseHandle(dv.out);
    nb_dev_close(&dv.src);
    if (rc != 0)
        DeleteFileA(out);
    return rc;
}
