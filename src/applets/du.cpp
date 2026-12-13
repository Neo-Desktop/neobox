/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * du.cpp - The "du" applet. Shows the disk usage of a directory.
 *
 * The functions are the same as those of Disk Usage (DU).
 *
 * Usage: du [-c | -t] [-l levels | -n | -v] [directory]
 *   -c         Write CSV.
 *   -t         Write values that tabs separate.
 *   -l levels  Show the subdirectories to this depth.
 *   -n         Do not go into subdirectories.
 *   -v         Show all subdirectories.
 *
 * The default directory is the current directory. "Size on disk"
 * includes NTFS compression and the cluster size of the volume.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbutil.h"

/* Totals of one directory tree. */
struct du_total {
    ULONGLONG files; /* Number of files. */
    ULONGLONG dirs;  /* Number of subdirectories. */
    ULONGLONG size;  /* Sum of the file sizes. */
    ULONGLONG disk;  /* Sum of the sizes on disk. */
};

/* Options and state of the applet. */
struct du_opts {
    char sep;        /* 0 for text, ',' for CSV, '\t' for tabs. */
    long levels;     /* Depth to show, or -1 for no subdirectory rows. */
    BOOL recurse;    /* Go into subdirectories. */
    ULONGLONG cluster; /* Cluster size of the volume in bytes. */
    DWORD(WINAPI *compressed)(LPCSTR, LPDWORD); /* GetCompressedFileSizeA. */
    unsigned long errors; /* Number of directories that it could not read. */
};

/*
 * Writes the usage text to standard error.
 */
static void du_usage(void)
{
    fprintf(stderr, "Usage: du [-c | -t] [-l levels | -n | -v] [directory]\n"
                    "  -c         Write CSV.\n"
                    "  -t         Write values that tabs separate.\n"
                    "  -l levels  Show the subdirectories to this depth.\n"
                    "  -n         Do not go into subdirectories.\n"
                    "  -v         Show all subdirectories.\n");
}

/*
 * Returns the size on disk of one file: the compressed size if
 * Windows gives it, rounded up to a full cluster.
 */
static ULONGLONG du_disk_size(const struct du_opts *o, const char *path,
                              ULONGLONG size)
{
    if (o->compressed != NULL) {
        DWORD high = 0;
        DWORD low;
        SetLastError(0);
        low = o->compressed(path, &high);
        if (low != INVALID_FILE_SIZE || GetLastError() == 0)
            size = ((ULONGLONG)high << 32) | low;
    }
    if (o->cluster > 1)
        size = (size + o->cluster - 1) / o->cluster * o->cluster;
    return size;
}

/*
 * Writes one row for a directory: the path and its totals.
 */
static void du_row(const struct du_opts *o, const char *path,
                   const struct du_total *t)
{
    char a[32], b[32], c[32], d[32];

    if (o->sep != 0) {
        printf("%s%c%s%c%s%c%s%c%s\n", path, o->sep, nb_format_u64(t->files, a, FALSE),
               o->sep, nb_format_u64(t->dirs, b, FALSE), o->sep,
               nb_format_u64(t->size, c, FALSE), o->sep, nb_format_u64(t->disk, d, FALSE));
        return;
    }
    printf("%14s  %s\n", nb_format_u64((t->size + 1023ULL) / 1024ULL, a, TRUE), path);
}

/*
 * Adds the totals of the directory dir (without a final backslash)
 * into t. depth is the depth of dir below the start directory.
 */
static void du_walk(struct du_opts *o, const char *dir, long depth,
                    struct du_total *t)
{
    WIN32_FIND_DATAA fd;
    char path[MAX_PATH * 2];
    struct du_total own;
    HANDLE f;

    memset(&own, 0, sizeof own);
    if (strlen(dir) + 3 >= sizeof path)
        return;
    sprintf(path, "%s\\*", dir);
    f = FindFirstFileA(path, &fd);
    if (f == INVALID_HANDLE_VALUE) {
        if (GetLastError() != ERROR_FILE_NOT_FOUND) {
            nb_win_error("du", dir, GetLastError());
            o->errors++;
        }
        return;
    }
    do {
        if (strcmp(fd.cFileName, ".") == 0 || strcmp(fd.cFileName, "..") == 0)
            continue;
        if (strlen(dir) + strlen(fd.cFileName) + 2 >= sizeof path)
            continue;
        sprintf(path, "%s\\%s", dir, fd.cFileName);
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            own.dirs++;
            /* Do not follow junctions and links: they can make loops. */
            if (o->recurse && !(fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT))
                du_walk(o, path, depth + 1, &own);
        } else {
            ULONGLONG size = ((ULONGLONG)fd.nFileSizeHigh << 32) | fd.nFileSizeLow;
            own.files++;
            own.size += size;
            own.disk += du_disk_size(o, path, size);
        }
    } while (FindNextFileA(f, &fd));
    FindClose(f);
    if (depth > 0 && (o->levels < 0 ? FALSE : depth <= o->levels))
        du_row(o, dir, &own);
    t->files += own.files;
    t->dirs += own.dirs;
    t->size += own.size;
    t->disk += own.disk;
}

/*
 * Finds the cluster size of the volume that holds the full path.
 * Returns 0 if it is not known.
 */
static ULONGLONG du_cluster_size(const char *full)
{
    char root[MAX_PATH];
    DWORD spc, bps, nfree, total;
    size_t n = 0;

    if (full[0] != '\0' && full[1] == ':') {
        n = 3;
    } else if (full[0] == '\\' && full[1] == '\\') {
        /* \\server\share\ : the root ends after the fourth backslash. */
        int seen = 0;
        while (full[n] != '\0' && seen < 4) {
            if (full[n] == '\\')
                seen++;
            n++;
        }
    }
    if (n == 0 || n + 2 >= sizeof root)
        return 0;
    memcpy(root, full, n);
    root[n] = '\0';
    if (root[n - 1] != '\\')
        strcat(root, "\\");
    if (!GetDiskFreeSpaceA(root, &spc, &bps, &nfree, &total))
        return 0;
    return (ULONGLONG)spc * bps;
}

/*
 * Entry function of the "du" applet.
 */
int nb_applet_du(int argc, char **argv)
{
    struct du_opts o;
    struct du_total t;
    struct nb_getopt st;
    char full[MAX_PATH * 2];
    char *part;
    const char *dir = ".";
    unsigned long n;
    DWORD attr;
    size_t len;
    int c;

    memset(&o, 0, sizeof o);
    memset(&t, 0, sizeof t);
    memset(&st, 0, sizeof st);
    o.levels = -1;
    o.recurse = TRUE;
    while ((c = nb_getopt(argc, argv, "ctl:nvq", &st)) != -1) {
        switch (c) {
        case 'c': o.sep = ','; break;
        case 't': o.sep = '\t'; break;
        case 'l':
            if (!nb_parse_ulong(st.arg, &n) || n > 100000UL) {
                fprintf(stderr, "du: incorrect level: %s\n", st.arg);
                return 2;
            }
            o.levels = (long)n;
            break;
        case 'n': o.recurse = FALSE; break;
        case 'v': o.levels = 0x7fffffffL; break;
        case 'q': break;
        default:
            du_usage();
            return 2;
        }
    }
    if (st.index < argc)
        dir = argv[st.index];
    if (st.index + 1 < argc) {
        du_usage();
        return 2;
    }
    if (GetFullPathNameA(dir, sizeof full, full, &part) == 0) {
        nb_win_error("du", dir, GetLastError());
        return 1;
    }
    attr = GetFileAttributesA(full);
    if (attr == INVALID_FILE_ATTRIBUTES || !(attr & FILE_ATTRIBUTE_DIRECTORY)) {
        fprintf(stderr, "du: %s is not a directory\n", full);
        return 1;
    }
    len = strlen(full);
    /* Remove a final backslash, but keep the root of a drive "C:\". */
    if (len > 3 && full[len - 1] == '\\')
        full[len - 1] = '\0';
    else if (len == 3 && full[2] == '\\')
        full[2] = '\0';
    o.cluster = du_cluster_size(full);
    if (!nb_is_win9x())
        o.compressed = (DWORD(WINAPI *)(LPCSTR, LPDWORD))(void *)nb_proc(
            "kernel32.dll", "GetCompressedFileSizeA");

    if (o.sep != 0)
        printf("Path%cFiles%cDirectories%cSize%cSizeOnDisk\n", o.sep, o.sep, o.sep,
               o.sep);
    du_walk(&o, full, 0, &t);
    if (o.sep != 0) {
        du_row(&o, full, &t);
    } else {
        char a[32];
        if (o.levels >= 0)
            du_row(&o, full, &t);
        printf("Files:        %s\n", nb_format_u64(t.files, a, TRUE));
        printf("Directories:  %s\n", nb_format_u64(t.dirs, a, TRUE));
        printf("Size:         %s bytes\n", nb_format_u64(t.size, a, TRUE));
        printf("Size on disk: %s bytes\n", nb_format_u64(t.disk, a, TRUE));
    }
    return o.errors ? 1 : 0;
}
