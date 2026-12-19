/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * diskmap.cpp - The "diskmap" applet. Shows a map of the clusters of a
 * volume: which parts are used and which are free. It can also mark
 * the clusters of one file on the map and list the fragments of that
 * file.
 *
 * The functions are the same as those of DiskView (as text).
 *
 * Usage: diskmap [-w width] [-h height] [-c] drive:
 *        diskmap [-w width] [-h height] [-c] -f file
 *   drive:  Show the map of this volume, for example C:.
 *   -f      Show the map of the volume of the file, mark the file on
 *           it, and list the fragments of the file.
 *   -w      The width of the map in characters, 16 to 200. The default
 *           is 64.
 *   -h      The height of the map in lines, 4 to 100. The default is 16.
 *   -c      Write CSV: the free areas of the volume, or the fragments of
 *           the file with -f.
 *
 * The map characters: "." all free, ":" less than half used, "+" more
 * than half used, "#" all used, "F" contains the file.
 *
 * The volume map needs an administrator. The fragments of a file do
 * not. The applet operates on NT 4.0 and later.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbutil.h"

#define DM_FSCTL_GET_VOLUME_BITMAP 0x0009006FUL
#define DM_FSCTL_GET_RETRIEVAL_POINTERS 0x00090073UL
#define DM_CHUNK (1024 * 1024)
#define DM_MAX_CELLS (200 * 100)

/* VOLUME_BITMAP_BUFFER, without the bitmap. */
struct dm_bitmap_head {
    LONGLONG start_lcn;
    LONGLONG bitmap_size;
};

/* One extent of RETRIEVAL_POINTERS_BUFFER. */
struct dm_extent {
    LONGLONG next_vcn;
    LONGLONG lcn;
};

/* RETRIEVAL_POINTERS_BUFFER, without the extents. */
struct dm_pointers_head {
    DWORD extent_count;
    DWORD pad;
    LONGLONG start_vcn;
};

/* The map and its statistics. */
static struct {
    int width, height, cells;
    LONGLONG total, used, free_runs, largest_free;
    DWORD used_in_cell[DM_MAX_CELLS];
    BOOL file_in_cell[DM_MAX_CELLS];
    LONGLONG per_cell; /* Clusters in each cell. */
    BOOL csv;
} dm;

/*
 * Returns the cell of the map that contains the cluster lcn.
 */
static int dm_cell(LONGLONG lcn)
{
    LONGLONG c = lcn / dm.per_cell;
    return c >= dm.cells ? dm.cells - 1 : (int)c;
}

/*
 * Records a free area of count clusters that starts at lcn. Writes a
 * CSV row if the CSV output is for the free areas.
 */
static void dm_free_run(LONGLONG lcn, LONGLONG count, BOOL write_csv)
{
    dm.free_runs++;
    if (count > dm.largest_free)
        dm.largest_free = count;
    if (write_csv) {
        char a[32], b[32];
        nb_format_u64((ULONGLONG)lcn, a, FALSE);
        nb_format_u64((ULONGLONG)count, b, FALSE);
        nb_csv_field(a, FALSE);
        nb_csv_field(b, TRUE);
    }
}

/*
 * Reads the cluster bitmap of the volume h and fills the map. Writes
 * the free areas as CSV if write_csv is TRUE. Returns a Windows error
 * code, or NO_ERROR.
 */
static DWORD dm_read_bitmap(HANDLE h, BOOL write_csv)
{
    BYTE *buf = (BYTE *)nb_alloc(DM_CHUNK + sizeof(struct dm_bitmap_head));
    struct dm_bitmap_head *head = (struct dm_bitmap_head *)buf;
    const BYTE *bits = buf + sizeof(struct dm_bitmap_head);
    LONGLONG start = 0, run_start = -1;
    DWORD got, err = NO_ERROR;
    BOOL first = TRUE;

    if (buf == NULL)
        return ERROR_NOT_ENOUGH_MEMORY;
    for (;;) {
        LONGLONG n, i;
        BOOL more;

        if (DeviceIoControl(h, DM_FSCTL_GET_VOLUME_BITMAP, &start, sizeof start, buf,
                            DM_CHUNK + sizeof(struct dm_bitmap_head), &got, NULL))
            more = FALSE;
        else if ((err = GetLastError()) == ERROR_MORE_DATA)
            more = TRUE;
        else
            break;
        err = NO_ERROR;
        if (first) {
            dm.total = head->start_lcn + head->bitmap_size;
            dm.per_cell = (dm.total + dm.cells - 1) / dm.cells;
            if (dm.per_cell == 0)
                dm.per_cell = 1;
            first = FALSE;
        }
        /* The bitmap in this answer: from start_lcn, at most the chunk. */
        n = head->bitmap_size;
        if (n > (LONGLONG)DM_CHUNK * 8)
            n = (LONGLONG)DM_CHUNK * 8;
        for (i = 0; i < n; i++) {
            LONGLONG lcn = head->start_lcn + i;
            BOOL used = (bits[i >> 3] >> (i & 7)) & 1;

            if (used) {
                dm.used++;
                dm.used_in_cell[dm_cell(lcn)]++;
                if (run_start >= 0) {
                    dm_free_run(run_start, lcn - run_start, write_csv);
                    run_start = -1;
                }
            } else if (run_start < 0) {
                run_start = lcn;
            }
        }
        start = head->start_lcn + n;
        if (!more || start >= dm.total)
            break;
    }
    if (err == NO_ERROR && run_start >= 0)
        dm_free_run(run_start, dm.total - run_start, write_csv);
    nb_free(buf);
    return err;
}

/*
 * Reads the fragments of the open file h. Marks them on the map if the
 * map exists, and writes them as text or CSV. Returns the number of
 * fragments, or -1 on failure.
 */
static int dm_file_extents(HANDLE h, BOOL show)
{
    BYTE *buf = (BYTE *)nb_alloc(DM_CHUNK);
    struct dm_pointers_head *head = (struct dm_pointers_head *)buf;
    const struct dm_extent *ext = (const struct dm_extent *)(buf + sizeof *head);
    LONGLONG vcn = 0;
    int fragments = 0;
    DWORD got, i;

    if (buf == NULL)
        return -1;
    if (show) {
        if (dm.csv)
            printf("\"Fragment\",\"File Offset (clusters)\",\"Disk Cluster\",\"Clusters\"\n");
        else
            printf("%8s %16s %16s %12s\n", "Fragment", "File cluster", "Disk cluster",
                   "Clusters");
    }
    for (;;) {
        BOOL more;
        LONGLONG prev;

        if (DeviceIoControl(h, DM_FSCTL_GET_RETRIEVAL_POINTERS, &vcn, sizeof vcn, buf,
                            DM_CHUNK, &got, NULL))
            more = FALSE;
        else if (GetLastError() == ERROR_MORE_DATA)
            more = TRUE;
        else if (GetLastError() == ERROR_HANDLE_EOF) {
            /* An empty file, or a small file in the MFT record. */
            break;
        } else {
            nb_free(buf);
            return -1;
        }
        prev = head->start_vcn;
        for (i = 0; i < head->extent_count; i++) {
            LONGLONG count = ext[i].next_vcn - prev;

            if (ext[i].lcn >= 0) {
                fragments++;
                if (dm.cells > 0 && dm.per_cell > 0) {
                    LONGLONG c;
                    for (c = ext[i].lcn; c < ext[i].lcn + count; c += dm.per_cell)
                        dm.file_in_cell[dm_cell(c)] = TRUE;
                    dm.file_in_cell[dm_cell(ext[i].lcn + count - 1)] = TRUE;
                }
                if (show) {
                    char f[16], a[32], b[32], d[32];
                    sprintf(f, "%d", fragments);
                    nb_format_u64((ULONGLONG)prev, a, FALSE);
                    nb_format_u64((ULONGLONG)ext[i].lcn, b, FALSE);
                    nb_format_u64((ULONGLONG)count, d, FALSE);
                    if (dm.csv) {
                        nb_csv_field(f, FALSE);
                        nb_csv_field(a, FALSE);
                        nb_csv_field(b, FALSE);
                        nb_csv_field(d, TRUE);
                    } else {
                        printf("%8s %16s %16s %12s\n", f, a, b, d);
                    }
                }
            }
            prev = ext[i].next_vcn;
        }
        vcn = prev;
        if (!more)
            break;
    }
    nb_free(buf);
    return fragments;
}

/*
 * Writes the map and the statistics.
 */
static void dm_print_map(const char *root, DWORD cluster_size)
{
    char a[32], b[32], c[32], d[32];
    int row, col;

    printf("Volume %s: %s clusters of %lu bytes\n", root,
           nb_format_u64((ULONGLONG)dm.total, a, TRUE), (unsigned long)cluster_size);
    printf("Used %s, free %s, %s free areas, the largest has %s clusters\n",
           nb_format_u64((ULONGLONG)dm.used, b, TRUE),
           nb_format_u64((ULONGLONG)(dm.total - dm.used), c, TRUE),
           nb_format_u64((ULONGLONG)dm.free_runs, d, TRUE),
           nb_format_u64((ULONGLONG)dm.largest_free, a, TRUE));
    printf("Each character is %s clusters.\n\n",
           nb_format_u64((ULONGLONG)dm.per_cell, a, TRUE));
    for (row = 0; row < dm.height; row++) {
        char line[204];
        for (col = 0; col < dm.width; col++) {
            int cell = row * dm.width + col;
            LONGLONG in_cell = dm.per_cell;
            DWORD used = dm.used_in_cell[cell];
            char ch;

            /* The last cell can have fewer clusters. */
            if ((LONGLONG)(cell + 1) * dm.per_cell > dm.total)
                in_cell = dm.total - (LONGLONG)cell * dm.per_cell;
            if (in_cell <= 0)
                ch = ' ';
            else if (dm.file_in_cell[cell])
                ch = 'F';
            else if (used == 0)
                ch = '.';
            else if ((LONGLONG)used >= in_cell)
                ch = '#';
            else if ((LONGLONG)used * 2 < in_cell)
                ch = ':';
            else
                ch = '+';
            line[col] = ch;
        }
        line[dm.width] = '\0';
        printf("  %s\n", line);
    }
    printf("\n  . free   : less than half used   + more than half used   # used"
           "   F the file\n");
}

/*
 * Entry function of the "diskmap" applet.
 */
int nb_applet_diskmap(int argc, char **argv)
{
    struct nb_getopt go;
    const char *file = NULL;
    unsigned long n;
    BOOL bad = FALSE;
    char root[MAX_PATH], volume[16];
    DWORD spc, bps, fc, tc, err;
    HANDLE hv, hf = INVALID_HANDLE_VALUE;
    int c, rc = 0;

    memset(&go, 0, sizeof go);
    memset(&dm, 0, sizeof dm);
    dm.width = 64;
    dm.height = 16;
    while ((c = nb_getopt(argc, argv, "w:h:f:c", &go)) != -1) {
        if (c == 'w' && nb_parse_ulong(go.arg, &n) && n >= 16 && n <= 200)
            dm.width = (int)n;
        else if (c == 'h' && nb_parse_ulong(go.arg, &n) && n >= 4 && n <= 100)
            dm.height = (int)n;
        else if (c == 'f')
            file = go.arg;
        else if (c == 'c')
            dm.csv = TRUE;
        else
            bad = TRUE;
    }
    if (bad || (file == NULL) != (go.index + 1 == argc) || go.index + 1 < argc) {
        fprintf(stderr, "Usage: diskmap [-w width] [-h height] [-c] drive:\n"
                        "       diskmap [-w width] [-h height] [-c] -f file\n"
                        "  -f  Mark this file on the map and list its fragments.\n"
                        "  -w  Map width, 16 to 200 (default 64).\n"
                        "  -h  Map height, 4 to 100 (default 16).\n"
                        "  -c  Write CSV (free areas, or the file fragments).\n");
        return 2;
    }
    if (nb_is_win9x()) {
        fprintf(stderr, "diskmap: this applet needs the NT family\n");
        return 1;
    }
    dm.cells = dm.width * dm.height;

    if (file != NULL) {
        char full[MAX_PATH], *part;
        if (GetFullPathNameA(file, sizeof full, full, &part) == 0 || full[1] != ':') {
            fprintf(stderr, "diskmap: %s: use a file on a drive letter\n", file);
            return 1;
        }
        sprintf(root, "%c:\\", full[0]);
        hf = CreateFileA(full, FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE |
                         FILE_SHARE_DELETE, NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS,
                         NULL);
        if (hf == INVALID_HANDLE_VALUE) {
            nb_win_error("diskmap", "cannot open the file", GetLastError());
            return 1;
        }
    } else {
        const char *d = argv[go.index];
        if (!((d[0] | 0x20) >= 'a' && (d[0] | 0x20) <= 'z' && d[1] == ':' &&
              (d[2] == '\0' || (d[2] == '\\' && d[3] == '\0')))) {
            fprintf(stderr, "diskmap: %s is not a drive, for example C:\n", d);
            return 2;
        }
        sprintf(root, "%c:\\", d[0] & ~0x20);
    }
    if (!GetDiskFreeSpaceA(root, &spc, &bps, &fc, &tc)) {
        spc = 1;
        bps = 0;
    }
    sprintf(volume, "\\\\.\\%c:", root[0]);

    /* The volume map needs an administrator; without it, show only
       the file fragments. */
    hv = CreateFileA(volume, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                     OPEN_EXISTING, 0, NULL);
    err = hv == INVALID_HANDLE_VALUE ? GetLastError() : NO_ERROR;
    if (err == NO_ERROR) {
        err = dm_read_bitmap(hv, FALSE);
        CloseHandle(hv);
    }
    if (dm.csv && file == NULL) {
        /* Read again for the CSV rows: the first read sized the map. */
        if (err == NO_ERROR) {
            hv = CreateFileA(volume, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                             OPEN_EXISTING, 0, NULL);
            printf("\"Free Area Start Cluster\",\"Clusters\"\n");
            memset(&dm.used_in_cell, 0, sizeof dm.used_in_cell);
            dm.used = dm.free_runs = dm.largest_free = 0;
            err = hv == INVALID_HANDLE_VALUE ? GetLastError() : dm_read_bitmap(hv, TRUE);
            if (hv != INVALID_HANDLE_VALUE)
                CloseHandle(hv);
        }
    }
    if (err != NO_ERROR) {
        if (err == ERROR_ACCESS_DENIED)
            fprintf(stderr, "diskmap: %c: the volume map needs an administrator\n", root[0]);
        else
            nb_win_error("diskmap", "cannot read the cluster bitmap", err);
        dm.cells = 0;
        if (file == NULL)
            return 1;
    }

    if (file != NULL) {
        int frags = dm_file_extents(hf, FALSE);
        CloseHandle(hf);
        if (frags < 0) {
            nb_win_error("diskmap", "cannot read the fragments of the file", GetLastError());
            return 1;
        }
        if (!dm.csv && dm.cells > 0)
            dm_print_map(root, spc * bps);
        hf = CreateFileA(file, FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE |
                         FILE_SHARE_DELETE, NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS,
                         NULL);
        if (!dm.csv)
            printf("\n%s: %d fragments\n", file, frags);
        if (hf != INVALID_HANDLE_VALUE) {
            dm_file_extents(hf, TRUE);
            CloseHandle(hf);
        }
        return rc;
    }
    if (!dm.csv)
        dm_print_map(root, spc * bps);
    return rc;
}
