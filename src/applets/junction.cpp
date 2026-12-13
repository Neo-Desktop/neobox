/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * junction.cpp - The "junction" applet. Makes, shows and deletes NTFS
 * junctions (directory mount points).
 *
 * The functions are the same as those of Junction.
 *
 * Usage: junction [-s] [-q] path         Show the reparse points.
 *        junction link target            Make a junction.
 *        junction -d link                Delete a junction.
 *   -s  Also examine the subdirectories.
 *   -q  Do not write errors about files that it cannot read.
 *
 * Junctions need NTFS 5 and Windows 2000 or later.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbutil.h"

#ifndef FILE_FLAG_OPEN_REPARSE_POINT
#define FILE_FLAG_OPEN_REPARSE_POINT 0x00200000
#endif
#define JN_FSCTL_SET 0x000900A4UL
#define JN_FSCTL_GET 0x000900A8UL
#define JN_FSCTL_DELETE 0x000900ACUL
#define JN_TAG_MOUNT_POINT 0xA0000003UL
#define JN_TAG_SYMLINK 0xA000000CUL
#define JN_BUF_SIZE 16384
#define JN_HEADER 8 /* Tag, data length and reserved fields. */

/* A reparse data buffer with the fields of a mount point or a link. */
struct jn_buf {
    DWORD tag;          /* Reparse tag. */
    WORD data_len;      /* Bytes of data after the header. */
    WORD reserved;      /* Zero. */
    WORD subst_off;     /* Byte offset of the substitute name. */
    WORD subst_len;     /* Byte length of the substitute name. */
    WORD print_off;     /* Byte offset of the print name. */
    WORD print_len;     /* Byte length of the print name. */
    BYTE rest[JN_BUF_SIZE - 16]; /* Names, or link flags and names. */
};

/* Options of the list mode. */
struct jn_opts {
    BOOL recurse;          /* Examine subdirectories. */
    BOOL quiet;            /* No error text for files it cannot read. */
    unsigned long found;   /* Number of reparse points found. */
};

/*
 * Writes the usage text to standard error.
 */
static void jn_usage(void)
{
    fprintf(stderr, "Usage: junction [-s] [-q] path\n"
                    "       junction link target\n"
                    "       junction -d link\n"
                    "  -s  Also examine the subdirectories.\n"
                    "  -q  Do not write errors for files that it cannot read.\n"
                    "  -d  Delete the junction.\n");
}

/*
 * Opens a file or directory without following a reparse point.
 * access is GENERIC_READ or GENERIC_WRITE.
 */
static HANDLE jn_open(const char *path, DWORD access)
{
    return CreateFileA(path, access, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                       OPEN_EXISTING,
                       FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, NULL);
}

/*
 * Converts the UTF-16 name at byte offset off and byte length len in
 * names into ANSI text in out (size bytes).
 */
static void jn_name(const BYTE *names, size_t avail, WORD off, WORD len, char *out,
                    int size)
{
    if ((size_t)off + len > avail) {
        out[0] = '\0';
        return;
    }
    nb_wide_to_ansi((const WCHAR *)(const void *)(names + off), len / 2, out, size);
}

/*
 * Writes the reparse data of one path. Returns TRUE if the path is a
 * reparse point.
 */
static BOOL jn_show(struct jn_opts *o, const char *path)
{
    static struct jn_buf buf;
    char print[MAX_PATH * 2], subst[MAX_PATH * 2];
    const BYTE *names;
    size_t avail;
    DWORD got = 0;
    HANDLE h = jn_open(path, GENERIC_READ);
    BOOL ok;

    if (h == INVALID_HANDLE_VALUE) {
        if (!o->quiet)
            nb_win_error("junction", path, GetLastError());
        return FALSE;
    }
    ok = DeviceIoControl(h, JN_FSCTL_GET, NULL, 0, &buf, sizeof buf, &got, NULL);
    CloseHandle(h);
    if (!ok || got < JN_HEADER)
        return FALSE;
    o->found++;
    names = buf.rest;
    avail = got > 16 ? got - 16 : 0;
    switch (buf.tag) {
    case JN_TAG_MOUNT_POINT:
        jn_name(names, avail, buf.subst_off, buf.subst_len, subst, sizeof subst);
        jn_name(names, avail, buf.print_off, buf.print_len, print, sizeof print);
        /* A volume mount point names a volume, not a directory. */
        printf("%s: %s\n", path,
               strncmp(subst, "\\??\\Volume{", 11) == 0 ? "MOUNT POINT" : "JUNCTION");
        break;
    case JN_TAG_SYMLINK:
        /* A symbolic link has 4 bytes of flags in front of the names. */
        names += 4;
        avail = avail > 4 ? avail - 4 : 0;
        jn_name(names, avail, buf.subst_off, buf.subst_len, subst, sizeof subst);
        jn_name(names, avail, buf.print_off, buf.print_len, print, sizeof print);
        printf("%s: SYMBOLIC LINK\n", path);
        break;
    default:
        printf("%s: REPARSE POINT (tag 0x%08lX)\n", path, (unsigned long)buf.tag);
        return TRUE;
    }
    printf("   Print Name     : %s\n", print);
    printf("   Substitute Name: %s\n\n", subst);
    return TRUE;
}

/*
 * Examines all entries of the directory dir and, with -s, its
 * subdirectories.
 */
static void jn_walk(struct jn_opts *o, const char *dir)
{
    WIN32_FIND_DATAA fd;
    char path[MAX_PATH * 2];
    HANDLE f;
    size_t dl = strlen(dir);
    const char *sep = (dl > 0 && dir[dl - 1] == '\\') ? "" : "\\";

    if (dl + 3 >= sizeof path)
        return;
    sprintf(path, "%s%s*", dir, sep);
    f = FindFirstFileA(path, &fd);
    if (f == INVALID_HANDLE_VALUE) {
        if (!o->quiet)
            nb_win_error("junction", dir, GetLastError());
        return;
    }
    do {
        if (strcmp(fd.cFileName, ".") == 0 || strcmp(fd.cFileName, "..") == 0)
            continue;
        if (dl + strlen(fd.cFileName) + 2 >= sizeof path)
            continue;
        sprintf(path, "%s%s%s", dir, sep, fd.cFileName);
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)
            jn_show(o, path);
        else if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
            jn_walk(o, path);
    } while (FindNextFileA(f, &fd));
    FindClose(f);
}

/*
 * Makes the junction link that points to the directory target.
 * Returns the exit code.
 */
static int jn_create(const char *link, const char *target)
{
    static struct jn_buf buf;
    char full[MAX_PATH], subst[MAX_PATH + 8];
    WCHAR *names = (WCHAR *)(void *)buf.rest;
    int slen, plen;
    DWORD attr, got;
    BOOL made = FALSE;
    HANDLE h;
    char *part;

    if (GetFullPathNameA(target, sizeof full, full, &part) == 0) {
        nb_win_error("junction", target, GetLastError());
        return 1;
    }
    attr = GetFileAttributesA(full);
    if (attr == INVALID_FILE_ATTRIBUTES || !(attr & FILE_ATTRIBUTE_DIRECTORY))
        fprintf(stderr, "junction: warning: %s is not a directory now\n", full);
    sprintf(subst, "\\??\\%s", full);

    memset(&buf, 0, sizeof buf);
    slen = MultiByteToWideChar(CP_ACP, 0, subst, -1, names, MAX_PATH + 8);
    plen = MultiByteToWideChar(CP_ACP, 0, full, -1, names + slen, MAX_PATH);
    if (slen == 0 || plen == 0) {
        nb_win_error("junction", full, GetLastError());
        return 1;
    }
    /* The lengths do not include the NUL; the offsets do. */
    buf.tag = JN_TAG_MOUNT_POINT;
    buf.subst_off = 0;
    buf.subst_len = (WORD)((slen - 1) * 2);
    buf.print_off = (WORD)(slen * 2);
    buf.print_len = (WORD)((plen - 1) * 2);
    buf.data_len = (WORD)(8 + (slen + plen) * 2);

    attr = GetFileAttributesA(link);
    if (attr == INVALID_FILE_ATTRIBUTES) {
        if (!CreateDirectoryA(link, NULL)) {
            nb_win_error("junction", link, GetLastError());
            return 1;
        }
        made = TRUE;
    } else if (!(attr & FILE_ATTRIBUTE_DIRECTORY) ||
               (attr & FILE_ATTRIBUTE_REPARSE_POINT)) {
        fprintf(stderr, "junction: %s exists and is not an empty directory\n", link);
        return 1;
    }
    h = jn_open(link, GENERIC_WRITE);
    if (h == INVALID_HANDLE_VALUE) {
        nb_win_error("junction", link, GetLastError());
        if (made)
            RemoveDirectoryA(link);
        return 1;
    }
    if (!DeviceIoControl(h, JN_FSCTL_SET, &buf, (DWORD)(JN_HEADER + buf.data_len), NULL,
                         0, &got, NULL)) {
        DWORD err = GetLastError();
        CloseHandle(h);
        nb_win_error("junction", link, err);
        if (made)
            RemoveDirectoryA(link);
        return 1;
    }
    CloseHandle(h);
    printf("Created: %s\nTargeted at: %s\n", link, full);
    return 0;
}

/*
 * Deletes the junction link: removes the reparse data and then the
 * empty directory. Returns the exit code.
 */
static int jn_delete(const char *link)
{
    struct jn_buf hdr;
    DWORD attr = GetFileAttributesA(link), got;
    HANDLE h;

    if (attr == INVALID_FILE_ATTRIBUTES) {
        nb_win_error("junction", link, GetLastError());
        return 1;
    }
    if (!(attr & FILE_ATTRIBUTE_REPARSE_POINT)) {
        fprintf(stderr, "junction: %s is not a reparse point\n", link);
        return 1;
    }
    h = jn_open(link, GENERIC_WRITE);
    if (h == INVALID_HANDLE_VALUE) {
        nb_win_error("junction", link, GetLastError());
        return 1;
    }
    memset(&hdr, 0, JN_HEADER);
    hdr.tag = JN_TAG_MOUNT_POINT;
    if (!DeviceIoControl(h, JN_FSCTL_DELETE, &hdr, JN_HEADER, NULL, 0, &got, NULL)) {
        DWORD err = GetLastError();
        CloseHandle(h);
        nb_win_error("junction", link, err);
        return 1;
    }
    CloseHandle(h);
    if (!RemoveDirectoryA(link)) {
        nb_win_error("junction", link, GetLastError());
        return 1;
    }
    printf("Deleted %s.\n", link);
    return 0;
}

/*
 * Entry function of the "junction" applet.
 */
int nb_applet_junction(int argc, char **argv)
{
    struct jn_opts o;
    struct nb_getopt st;
    BOOL del = FALSE;
    int c, i, nargs;

    memset(&o, 0, sizeof o);
    memset(&st, 0, sizeof st);
    while ((c = nb_getopt(argc, argv, "sqd", &st)) != -1) {
        switch (c) {
        case 's': o.recurse = TRUE; break;
        case 'q': o.quiet = TRUE; break;
        case 'd': del = TRUE; break;
        default:
            jn_usage();
            return 2;
        }
    }
    nargs = argc - st.index;
    if (nargs < 1 || (del && nargs != 1) || nargs > 2 ||
        (nargs == 2 && (o.recurse || o.quiet))) {
        jn_usage();
        return 2;
    }
    if (!nb_nt_at_least(5, 0)) {
        fprintf(stderr, "junction: this needs Windows 2000 or later\n");
        return 1;
    }
    if (del)
        return jn_delete(argv[st.index]);
    if (nargs == 2)
        return jn_create(argv[st.index], argv[st.index + 1]);

    for (i = st.index; i < argc; i++) {
        DWORD attr = GetFileAttributesA(argv[i]);
        if (attr == INVALID_FILE_ATTRIBUTES) {
            nb_win_error("junction", argv[i], GetLastError());
            continue;
        }
        if (attr & FILE_ATTRIBUTE_REPARSE_POINT)
            jn_show(&o, argv[i]);
        else if (o.recurse && (attr & FILE_ATTRIBUTE_DIRECTORY))
            jn_walk(&o, argv[i]);
    }
    if (o.found == 0)
        printf("No reparse points found.\n");
    return 0;
}
