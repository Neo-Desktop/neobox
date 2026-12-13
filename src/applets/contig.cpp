/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * contig.cpp - The "contig" applet. Shows the fragments of files and
 * moves each file into one contiguous area of the disk.
 *
 * The functions are the same as those of Contig.
 *
 * Usage: contig [-a] [-s] [-v] [-q] file ...
 *   -a  Show the fragments only. Do not move the files.
 *   -s  Also do the files in the subdirectories.
 *   -v  Show each fragment.
 *   -q  Show the totals only.
 *
 * A file name can contain "*" and "?". The applet uses the defragment
 * functions of the file system (FSCTL_GET_RETRIEVAL_POINTERS,
 * FSCTL_GET_VOLUME_BITMAP and FSCTL_MOVE_FILE). These functions are on
 * Windows NT 4.0 and later. To move files, the applet must run as an
 * administrator.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>
#include <winioctl.h>

#include "../applet.h"
#include "../lib/nbutil.h"

#define CG_GET_RETRIEVAL 0x00090073UL /* FSCTL_GET_RETRIEVAL_POINTERS */
#define CG_GET_BITMAP 0x0009006FUL    /* FSCTL_GET_VOLUME_BITMAP */
#define CG_MOVE_FILE 0x00090074UL     /* FSCTL_MOVE_FILE */

/* One extent of a file: the clusters from the previous VCN to next_vcn. */
struct cg_extent {
    LONGLONG next_vcn; /* First VCN after the extent. */
    LONGLONG lcn;      /* First LCN of the extent, or -1 if not on disk. */
};

/* Input of FSCTL_MOVE_FILE (MOVE_FILE_DATA). */
struct cg_move {
    HANDLE file;
    LONGLONG start_vcn;
    LONGLONG start_lcn;
    DWORD count;
};

/* The options and the totals of one run. */
struct cg_state {
    BOOL analyze, recurse, verbose, quiet;
    unsigned long files, fragments, moved, failed;
};

/*
 * Reads the extents of an open file into a new array. Sets *count to
 * the number of extents and *start to the first VCN. Returns NULL if
 * the file system does not give the extents. The caller releases the
 * array with nb_free(). A file with no clusters gives a valid array
 * with *count set to 0.
 */
static struct cg_extent *cg_extents(HANDLE h, DWORD *count, LONGLONG *start)
{
    DWORD size = 4096, got;
    BYTE *buf = NULL;
    LONGLONG vcn = 0;

    for (;;) {
        nb_free(buf);
        buf = (BYTE *)nb_alloc(size);
        if (buf == NULL)
            return NULL;
        if (DeviceIoControl(h, CG_GET_RETRIEVAL, &vcn, sizeof vcn, buf, size, &got, NULL))
            break;
        if (GetLastError() == ERROR_HANDLE_EOF) {
            /* A small file that is in the MFT has no clusters. */
            *count = 0;
            *start = 0;
            return (struct cg_extent *)buf;
        }
        if (GetLastError() != ERROR_MORE_DATA || size > 64UL * 1024 * 1024) {
            nb_free(buf);
            return NULL;
        }
        size *= 2;
    }
    /* RETRIEVAL_POINTERS_BUFFER: DWORD count, LONGLONG StartingVcn, extents. */
    *count = *(DWORD *)buf;
    *start = *(LONGLONG *)(buf + 8);
    memmove(buf, buf + 16, (size_t)*count * sizeof(struct cg_extent));
    return (struct cg_extent *)buf;
}

/*
 * Counts the fragments of the extents. Two extents are one fragment if
 * the second starts on the disk where the first ends. Extents that are
 * not on the disk (sparse or compressed areas) do not count. Sets
 * *clusters to the number of clusters on the disk.
 */
static unsigned long cg_count(const struct cg_extent *e, DWORD n, LONGLONG start,
                              LONGLONG *clusters)
{
    unsigned long frags = 0;
    LONGLONG vcn = start, end_lcn = -1;
    DWORD i;

    *clusters = 0;
    for (i = 0; i < n; i++) {
        LONGLONG len = e[i].next_vcn - vcn;
        if (e[i].lcn != -1) {
            if (e[i].lcn != end_lcn)
                frags++;
            end_lcn = e[i].lcn + len;
            *clusters += len;
        }
        vcn = e[i].next_vcn;
    }
    return frags;
}

/*
 * Finds a free area of at least need clusters on the volume. Reads the
 * volume bitmap in parts. Returns the first LCN, or -1 if there is no
 * such area.
 */
static LONGLONG cg_find_free(HANDLE vol, LONGLONG need)
{
    const DWORD size = 64 * 1024;
    BYTE *buf = (BYTE *)nb_alloc(size);
    LONGLONG lcn = 0, run_start = -1, run_len = 0, result = -1;

    if (buf == NULL)
        return -1;
    for (;;) {
        DWORD got = 0;
        BOOL more;
        LONGLONG first, bits, i;
        if (!DeviceIoControl(vol, CG_GET_BITMAP, &lcn, sizeof lcn, buf, size, &got, NULL)) {
            if (GetLastError() != ERROR_MORE_DATA)
                break;
            more = TRUE;
        } else {
            more = FALSE;
        }
        /* VOLUME_BITMAP_BUFFER: StartingLcn, BitmapSize, then the bits. */
        first = *(LONGLONG *)buf;
        bits = *(LONGLONG *)(buf + 8);
        if (more && bits > (LONGLONG)(size - 16) * 8)
            bits = (LONGLONG)(size - 16) * 8;
        for (i = 0; i < bits; i++) {
            if ((buf[16 + i / 8] & (1 << (i % 8))) == 0) {
                if (run_start < 0) {
                    run_start = first + i;
                    run_len = 0;
                }
                if (++run_len >= need) {
                    result = run_start;
                    break;
                }
            } else {
                run_start = -1;
            }
        }
        if (result >= 0 || !more || bits == 0)
            break;
        lcn = first + bits;
    }
    nb_free(buf);
    return result;
}

/*
 * Moves all clusters of the file h to one free area of the volume vol.
 * Returns TRUE if the move is complete.
 */
static BOOL cg_defrag(HANDLE vol, HANDLE h, const struct cg_extent *e, DWORD n,
                      LONGLONG start, LONGLONG clusters)
{
    LONGLONG target = cg_find_free(vol, clusters), vcn = start;
    DWORD i, got;

    if (target < 0) {
        SetLastError(ERROR_DISK_FULL);
        return FALSE;
    }
    for (i = 0; i < n; i++) {
        LONGLONG len = e[i].next_vcn - vcn;
        if (e[i].lcn != -1) {
            struct cg_move mv;
            mv.file = h;
            mv.start_vcn = vcn;
            mv.start_lcn = target;
            mv.count = (DWORD)len;
            if (!DeviceIoControl(vol, CG_MOVE_FILE, &mv, sizeof mv, NULL, 0, &got, NULL))
                return FALSE;
            target += len;
        }
        vcn = e[i].next_vcn;
    }
    return TRUE;
}

/*
 * Opens the volume of the file path, for example "\\.\C:". Returns
 * INVALID_HANDLE_VALUE if the path has no drive letter.
 */
static HANDLE cg_open_volume(const char *path)
{
    char vol[8];

    if (path[0] == '\0' || path[1] != ':')
        return INVALID_HANDLE_VALUE;
    lstrcpyA(vol, "\\\\.\\X:");
    vol[4] = path[0];
    return CreateFileA(vol, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                       OPEN_EXISTING, 0, NULL);
}

/*
 * Shows the fragments of one file and, without -a, defragments it.
 */
static void cg_file(struct cg_state *st, const char *path)
{
    struct cg_extent *e;
    DWORD n, i;
    LONGLONG start, clusters;
    unsigned long frags;
    HANDLE h;

    h = CreateFileA(path, FILE_READ_ATTRIBUTES | SYNCHRONIZE,
                    FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
                    0, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        nb_win_error("contig", path, GetLastError());
        st->failed++;
        return;
    }
    e = cg_extents(h, &n, &start);
    if (e == NULL) {
        nb_win_error("contig", path, GetLastError());
        st->failed++;
        CloseHandle(h);
        return;
    }
    frags = cg_count(e, n, start, &clusters);
    st->files++;
    if (st->verbose) {
        LONGLONG vcn = start;
        for (i = 0; i < n; i++) {
            char a[32], b[32];
            if (e[i].lcn != -1)
                printf("   Fragment %lu: LCN %s, %s clusters\n", (unsigned long)i + 1,
                       nb_format_u64((ULONGLONG)e[i].lcn, a, FALSE),
                       nb_format_u64((ULONGLONG)(e[i].next_vcn - vcn), b, FALSE));
            vcn = e[i].next_vcn;
        }
    }
    if (st->analyze || frags <= 1) {
        if (!st->quiet)
            printf("%s is in %lu fragment%s\n", path, frags, frags == 1 ? "" : "s");
        st->fragments += frags;
    } else {
        HANDLE vol = cg_open_volume(path);
        if (vol != INVALID_HANDLE_VALUE && cg_defrag(vol, h, e, n, start, clusters)) {
            st->moved++;
            st->fragments += 1;
            if (!st->quiet)
                printf("%s: %lu fragments -> 1 fragment\n", path, frags);
        } else {
            nb_win_error("contig", path, GetLastError());
            st->fragments += frags;
            st->failed++;
        }
        if (vol != INVALID_HANDLE_VALUE)
            CloseHandle(vol);
    }
    nb_free(e);
    CloseHandle(h);
}

/*
 * Does the files that match pattern (a full path with "*" or "?" in the
 * last part). With -s, also does the same pattern in each
 * subdirectory. Returns the number of files that matched.
 */
static unsigned long cg_pattern(struct cg_state *st, const char *pattern)
{
    char dir[MAX_PATH], path[MAX_PATH];
    const char *mask = nb_base_name(pattern);
    size_t dlen = (size_t)(mask - pattern);
    WIN32_FIND_DATAA fd;
    unsigned long found = 0;
    HANDLE f;

    if (dlen >= sizeof dir)
        return 0;
    memcpy(dir, pattern, dlen);
    dir[dlen] = '\0';
    f = FindFirstFileA(pattern, &fd);
    if (f != INVALID_HANDLE_VALUE) {
        do {
            if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0)
                continue;
            if (dlen + lstrlenA(fd.cFileName) + 1 > sizeof path)
                continue;
            wsprintfA(path, "%s%s", dir, fd.cFileName);
            cg_file(st, path);
            found++;
        } while (FindNextFileA(f, &fd));
        FindClose(f);
    }
    if (!st->recurse || dlen + 4 > sizeof path)
        return found;
    wsprintfA(path, "%s*", dir);
    f = FindFirstFileA(path, &fd);
    if (f == INVALID_HANDLE_VALUE)
        return found;
    do {
        char sub[MAX_PATH];
        if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0 ||
            lstrcmpA(fd.cFileName, ".") == 0 || lstrcmpA(fd.cFileName, "..") == 0 ||
            (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0)
            continue;
        if (dlen + lstrlenA(fd.cFileName) + lstrlenA(mask) + 2 > sizeof sub)
            continue;
        wsprintfA(sub, "%s%s\\%s", dir, fd.cFileName, mask);
        found += cg_pattern(st, sub);
    } while (FindNextFileA(f, &fd));
    FindClose(f);
    return found;
}

/*
 * Writes the usage text.
 */
static void cg_usage(void)
{
    fprintf(stderr, "Usage: contig [-a] [-s] [-v] [-q] file ...\n"
                    "  -a  Show the fragments only. Do not move the files.\n"
                    "  -s  Also do the files in the subdirectories.\n"
                    "  -v  Show each fragment.\n"
                    "  -q  Show the totals only.\n");
}

/*
 * Entry function of the "contig" applet.
 */
int nb_applet_contig(int argc, char **argv)
{
    struct cg_state st;
    struct nb_getopt go;
    int c, i;

    memset(&st, 0, sizeof st);
    memset(&go, 0, sizeof go);
    while ((c = nb_getopt(argc, argv, "asvq", &go)) != -1) {
        switch (c) {
        case 'a': st.analyze = TRUE; break;
        case 's': st.recurse = TRUE; break;
        case 'v': st.verbose = TRUE; break;
        case 'q': st.quiet = TRUE; break;
        default: cg_usage(); return 2;
        }
    }
    if (go.index >= argc) {
        cg_usage();
        return 2;
    }
    if (!nb_nt_at_least(4, 0)) {
        fprintf(stderr, "contig: this version of Windows has no defragment functions\n");
        return 1;
    }
    for (i = go.index; i < argc; i++) {
        char full[MAX_PATH];
        char *part;
        if (GetFullPathNameA(argv[i], sizeof full, full, &part) == 0) {
            nb_win_error("contig", argv[i], GetLastError());
            st.failed++;
            continue;
        }
        if (strpbrk(nb_base_name(full), "*?") != NULL || st.recurse) {
            if (cg_pattern(&st, full) == 0 && !st.recurse) {
                fprintf(stderr, "contig: no file matches %s\n", argv[i]);
                st.failed++;
            }
        } else {
            cg_file(&st, full);
        }
    }
    printf("\nSummary:\n");
    printf("     Number of files processed:   %lu\n", st.files);
    if (!st.analyze)
        printf("     Number of files defragmented: %lu\n", st.moved);
    printf("     Number of files with errors: %lu\n", st.failed);
    if (st.files > 0)
        printf("     Average fragmentation:       %lu.%02lu frags/file\n", st.fragments / st.files,
               (st.fragments * 100 / st.files) % 100);
    return st.failed > 0 ? 1 : 0;
}
