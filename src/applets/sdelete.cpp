/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * sdelete.cpp - The "sdelete" applet. Overwrites files before it deletes
 * them, and overwrites the free space of a drive.
 *
 * The functions are the same as those of SDelete.
 *
 * Usage: sdelete [-p passes] [-r] [-s] [-q] file | directory | pattern ...
 *        sdelete [-p passes] -z | -c drive
 *   -p passes  Number of overwrite passes. The default is 1.
 *   -r         Also delete read-only files.
 *   -s         Also go into subdirectories, and delete them.
 *   -q         Do not write each file name.
 *   -z         Overwrite the free space of the drive with zeros.
 *   -c         Overwrite the free space of the drive with random data.
 *
 * Each pass writes the full file through to the disk. Pass 1 writes
 * random data, pass 2 zeros, pass 3 ones (0xFF), then the cycle starts
 * again. Then the applet gives the file a new name 26 times, sets its
 * size to zero and deletes it, so that the directory entry also has no
 * useful data.
 *
 * Limits: on NTFS, a compressed, sparse or encrypted file can move to
 * new clusters when it is written. The old clusters then keep the data
 * until free space is overwritten. Use -c or -z after you delete such
 * files. Small files that NTFS keeps in the MFT are overwritten in
 * place.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbutil.h"

#define SD_CHUNK (64 * 1024)
#define SD_FILL_NAME "neobox-sdelete.tmp"

/* Options and state of the applet. */
struct sd_opts {
    unsigned long passes;  /* Number of overwrite passes. */
    BOOL readonly;         /* Delete read-only files. */
    BOOL recurse;          /* Go into subdirectories. */
    BOOL quiet;            /* Do not write each file name. */
    unsigned long done;    /* Files deleted. */
    unsigned long errors;  /* Files that it could not delete. */
    DWORD seed;            /* State of the random number generator. */
};

/*
 * Writes the usage text to standard error.
 */
static void sd_usage(void)
{
    fprintf(stderr,
            "Usage: sdelete [-p passes] [-r] [-s] [-q] file | directory | pattern ...\n"
            "       sdelete [-p passes] -z | -c drive\n"
            "  -p passes  Number of overwrite passes (default 1).\n"
            "  -r         Also delete read-only files.\n"
            "  -s         Also go into subdirectories, and delete them.\n"
            "  -q         Do not write each file name.\n"
            "  -z         Overwrite the free space with zeros.\n"
            "  -c         Overwrite the free space with random data.\n");
}

/*
 * Fills buf with the pattern of pass number pass (0, 1, 2, ...): random
 * data, zeros or ones. The random data comes from an xorshift
 * generator; it does not have to be unpredictable, only not the old
 * data.
 */
static void sd_fill(struct sd_opts *o, BYTE *buf, size_t size, unsigned long pass)
{
    size_t i;

    switch (pass % 3) {
    case 0:
        for (i = 0; i + 4 <= size; i += 4) {
            o->seed ^= o->seed << 13;
            o->seed ^= o->seed >> 17;
            o->seed ^= o->seed << 5;
            memcpy(buf + i, &o->seed, 4);
        }
        break;
    case 1: memset(buf, 0x00, size); break;
    default: memset(buf, 0xFF, size); break;
    }
}

/*
 * Overwrites the data of an open file in all passes. Returns 0, or a
 * Windows error code.
 */
static DWORD sd_overwrite(struct sd_opts *o, HANDLE h)
{
    static BYTE buf[SD_CHUNK];
    DWORD high = 0, low, done;
    ULONGLONG size, pos;
    unsigned long pass;

    low = GetFileSize(h, &high);
    if (low == INVALID_FILE_SIZE && GetLastError() != NO_ERROR)
        return GetLastError();
    size = ((ULONGLONG)high << 32) | low;
    for (pass = 0; pass < o->passes; pass++) {
        LONG hi = 0;
        sd_fill(o, buf, sizeof buf, pass);
        if (SetFilePointer(h, 0, &hi, FILE_BEGIN) == INVALID_SET_FILE_POINTER &&
            GetLastError() != NO_ERROR)
            return GetLastError();
        for (pos = 0; pos < size; pos += SD_CHUNK) {
            DWORD n = (DWORD)(size - pos < SD_CHUNK ? size - pos : SD_CHUNK);
            if (pass % 3 == 0)
                sd_fill(o, buf, n, pass);
            if (!WriteFile(h, buf, n, &done, NULL) || done != n)
                return GetLastError();
        }
        if (!FlushFileBuffers(h))
            return GetLastError();
    }
    return 0;
}

/*
 * Gives the file at path (in directory dir) new names of the same
 * length, from "AAA..." to "ZZZ...". Writes the last name into out
 * (MAX_PATH bytes). If a rename fails, out keeps the last good name.
 */
static void sd_rename(const char *dir, const char *path, char *out)
{
    const char *base = nb_base_name(path);
    size_t len = strlen(base);
    char cur[MAX_PATH * 2], next[MAX_PATH * 2], name[MAX_PATH];
    int letter;

    lstrcpynA(cur, path, sizeof cur);
    if (len == 0 || len >= sizeof name || strlen(dir) + len >= sizeof next) {
        lstrcpynA(out, cur, MAX_PATH);
        return;
    }
    for (letter = 'A'; letter <= 'Z'; letter++) {
        memset(name, letter, len);
        name[len] = '\0';
        sprintf(next, "%s%s", dir, name);
        if (!MoveFileA(cur, next))
            break;
        strcpy(cur, next);
    }
    lstrcpynA(out, cur, MAX_PATH);
}

/*
 * Overwrites and deletes one file. dir is the directory part of path,
 * with a final backslash, or empty.
 */
static void sd_file(struct sd_opts *o, const char *dir, const char *path)
{
    char last[MAX_PATH];
    DWORD attr = GetFileAttributesA(path), err;
    HANDLE h;

    if (attr == INVALID_FILE_ATTRIBUTES) {
        nb_win_error("sdelete", path, GetLastError());
        o->errors++;
        return;
    }
    if (attr & FILE_ATTRIBUTE_READONLY) {
        if (!o->readonly) {
            fprintf(stderr, "sdelete: %s is read-only (use -r)\n", path);
            o->errors++;
            return;
        }
        SetFileAttributesA(path, attr & ~(DWORD)FILE_ATTRIBUTE_READONLY);
    }
    if (attr & (FILE_ATTRIBUTE_COMPRESSED | 0x200 /* sparse */ | 0x4000 /* encrypted */))
        fprintf(stderr,
                "sdelete: warning: %s is compressed, sparse or encrypted; old clusters can "
                "keep data (use -c or -z after)\n",
                path);
    h = CreateFileA(path, GENERIC_WRITE, 0, NULL, OPEN_EXISTING,
                    FILE_FLAG_WRITE_THROUGH, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        nb_win_error("sdelete", path, GetLastError());
        o->errors++;
        return;
    }
    err = sd_overwrite(o, h);
    if (err == 0) {
        /* Size zero, so that no data stays with the file record. */
        SetFilePointer(h, 0, NULL, FILE_BEGIN);
        SetEndOfFile(h);
    }
    CloseHandle(h);
    if (err != 0) {
        nb_win_error("sdelete", path, err);
        o->errors++;
        return;
    }
    sd_rename(dir, path, last);
    if (!DeleteFileA(last)) {
        nb_win_error("sdelete", last, GetLastError());
        o->errors++;
        return;
    }
    o->done++;
    if (!o->quiet)
        printf("Deleted %s\n", path);
}

/*
 * Deletes the entries of the directory dir (with a final backslash)
 * that agree with pattern. With -s, it also goes into the
 * subdirectories and deletes them when they are empty.
 */
static void sd_walk(struct sd_opts *o, const char *dir, const char *pattern)
{
    WIN32_FIND_DATAA fd;
    char path[MAX_PATH * 2];
    HANDLE f;

    if (strlen(dir) + strlen(pattern) >= sizeof path)
        return;
    sprintf(path, "%s%s", dir, pattern);
    f = FindFirstFileA(path, &fd);
    if (f != INVALID_HANDLE_VALUE) {
        do {
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
                continue;
            if (strlen(dir) + strlen(fd.cFileName) >= sizeof path)
                continue;
            sprintf(path, "%s%s", dir, fd.cFileName);
            sd_file(o, dir, path);
        } while (FindNextFileA(f, &fd));
        FindClose(f);
    }
    if (!o->recurse)
        return;
    sprintf(path, "%s*", dir);
    f = FindFirstFileA(path, &fd);
    if (f == INVALID_HANDLE_VALUE)
        return;
    do {
        char sub[MAX_PATH * 2];
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ||
            strcmp(fd.cFileName, ".") == 0 || strcmp(fd.cFileName, "..") == 0)
            continue;
        if (strlen(dir) + strlen(fd.cFileName) + 2 >= sizeof sub)
            continue;
        sprintf(sub, "%s%s", dir, fd.cFileName);
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) {
            /* Remove the link only. Do not go into its target. */
            RemoveDirectoryA(sub);
            continue;
        }
        strcat(sub, "\\");
        sd_walk(o, sub, pattern);
        sub[strlen(sub) - 1] = '\0';
        if (strcmp(pattern, "*") == 0 && RemoveDirectoryA(sub) && !o->quiet)
            printf("Deleted %s\\\n", sub);
    } while (FindNextFileA(f, &fd));
    FindClose(f);
}

/*
 * Writes one fill file until the drive is full or the file reaches the
 * size limit of the file system (4 GB on FAT32). Returns the number of
 * bytes written. Leaves the file in place.
 */
static ULONGLONG sd_fill_file(struct sd_opts *o, const char *path, unsigned long pattern)
{
    static BYTE buf[SD_CHUNK];
    ULONGLONG total = 0;
    DWORD done;
    HANDLE h = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS,
                           FILE_ATTRIBUTE_HIDDEN | FILE_FLAG_WRITE_THROUGH, NULL);

    if (h == INVALID_HANDLE_VALUE)
        return 0;
    sd_fill(o, buf, sizeof buf, pattern);
    for (;;) {
        if (pattern % 3 == 0)
            sd_fill(o, buf, sizeof buf, pattern);
        if (!WriteFile(h, buf, sizeof buf, &done, NULL) || done == 0)
            break;
        total += done;
    }
    /* Fill the last part, smaller than one chunk, in sectors. */
    while (WriteFile(h, buf, 512, &done, NULL) && done > 0)
        total += done;
    FlushFileBuffers(h);
    CloseHandle(h);
    return total;
}

/*
 * Overwrites the free space of a drive: it writes fill files until the
 * drive is full, then deletes them. zeros is TRUE for -z. Returns the
 * exit code.
 */
static int sd_free_space(struct sd_opts *o, const char *drive, BOOL zeros)
{
    char root[MAX_PATH], path[MAX_PATH + 48], num[32];
    ULONGLONG total = 0;
    unsigned long pass, n, files = 0;
    size_t len;

    lstrcpynA(root, drive, MAX_PATH - 2);
    len = strlen(root);
    if (len == 0)
        return 2;
    if (root[len - 1] != '\\' && root[len - 1] != '/')
        strcat(root, "\\");
    if (GetFileAttributesA(root) == INVALID_FILE_ATTRIBUTES) {
        nb_win_error("sdelete", root, GetLastError());
        return 1;
    }
    for (pass = 0; pass < o->passes; pass++) {
        unsigned long pattern = zeros ? 1 : pass; /* -z: zeros in each pass. */
        printf("Pass %lu: writing the free space of %s...\n", pass + 1, root);
        total = 0;
        /* More than one file: FAT32 permits at most 4 GB in a file. */
        for (n = 0;; n++) {
            ULONGLONG got;
            sprintf(path, "%s%s.%lu", root, SD_FILL_NAME, n);
            got = sd_fill_file(o, path, pattern);
            total += got;
            if (got == 0) {
                DeleteFileA(path);
                break;
            }
        }
        files = n;
        for (n = 0; n < files; n++) {
            sprintf(path, "%s%s.%lu", root, SD_FILL_NAME, n);
            DeleteFileA(path);
        }
    }
    printf("Overwrote %s bytes of free space.\n", nb_format_u64(total, num, TRUE));
    return 0;
}

/*
 * Entry function of the "sdelete" applet.
 */
int nb_applet_sdelete(int argc, char **argv)
{
    struct sd_opts o;
    struct nb_getopt st;
    int c, i, free_mode = 0;

    memset(&o, 0, sizeof o);
    memset(&st, 0, sizeof st);
    o.passes = 1;
    o.seed = GetTickCount() ^ (GetCurrentProcessId() << 16) ^ 0x9E3779B9UL;
    if (o.seed == 0)
        o.seed = 1;
    while ((c = nb_getopt(argc, argv, "p:rsqzc", &st)) != -1) {
        switch (c) {
        case 'p':
            if (!nb_parse_ulong(st.arg, &o.passes) || o.passes == 0 || o.passes > 100) {
                fprintf(stderr, "sdelete: incorrect number of passes: %s\n", st.arg);
                return 2;
            }
            break;
        case 'r': o.readonly = TRUE; break;
        case 's': o.recurse = TRUE; break;
        case 'q': o.quiet = TRUE; break;
        case 'z': free_mode = 'z'; break;
        case 'c': free_mode = 'c'; break;
        default:
            sd_usage();
            return 2;
        }
    }
    if (st.index >= argc || (free_mode != 0 && argc - st.index != 1)) {
        sd_usage();
        return 2;
    }
    if (free_mode != 0)
        return sd_free_space(&o, argv[st.index], free_mode == 'z');

    for (i = st.index; i < argc; i++) {
        const char *arg = argv[i];
        const char *base = nb_base_name(arg);
        DWORD attr = GetFileAttributesA(arg);
        char dir[MAX_PATH * 2];
        size_t dl = (size_t)(base - arg);

        if (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY)) {
            size_t len = strlen(arg);
            if (!o.recurse) {
                fprintf(stderr, "sdelete: %s is a directory (use -s)\n", arg);
                o.errors++;
                continue;
            }
            if (len + 2 >= sizeof dir)
                continue;
            strcpy(dir, arg);
            if (len > 0 && dir[len - 1] != '\\' && dir[len - 1] != '/')
                strcat(dir, "\\");
            sd_walk(&o, dir, "*");
            dir[strlen(dir) - 1] = '\0';
            if (RemoveDirectoryA(dir) && !o.quiet)
                printf("Deleted %s\\\n", dir);
            continue;
        }
        if (dl >= sizeof dir)
            continue;
        memcpy(dir, arg, dl);
        dir[dl] = '\0';
        if (strpbrk(base, "*?") == NULL && !o.recurse) {
            sd_file(&o, dir, arg);
            continue;
        }
        {
            unsigned long before = o.done + o.errors;
            sd_walk(&o, dir, base);
            if (o.done + o.errors == before) {
                fprintf(stderr, "sdelete: no files agree with %s\n", arg);
                o.errors++;
            }
        }
    }
    if (!o.quiet || o.errors != 0)
        printf("%lu file(s) deleted, %lu error(s).\n", o.done, o.errors);
    return o.errors ? 1 : 0;
}
