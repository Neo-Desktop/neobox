/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * tree.cpp - The "tree" applet. Shows the folders and files below a
 * folder as a tree, as tree does on Linux.
 *
 * Usage: tree [-a] [-d] [-f] [-s] [-L level] [-P pattern] [folder ...]
 *   -a  Also show hidden and system files.
 *   -d  Show only folders.
 *   -f  Show the full path of each item.
 *   -s  Show the size of each file.
 *   -L  Go down at most this number of levels.
 *   -P  Show only the files whose name contains this text. Folders
 *       always show.
 *   folder  The default is the current folder.
 *
 * The lines use the characters "|", "`" and "-", so that each code
 * page shows them. The last line gives the number of folders and files.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbutil.h"

#define TR_MAX_DEPTH 64

/* One item of a folder. */
struct tr_item {
    char name[MAX_PATH];
    BOOL dir;
    ULONGLONG size;
};

/* The options and the counters. */
static struct {
    BOOL all, dirs_only, full, sizes;
    unsigned long max_level;
    const char *pattern;
    unsigned long ndirs, nfiles;
    BOOL last[TR_MAX_DEPTH]; /* TRUE if the item at each level is the last. */
} tr;

/*
 * Compares two items by name, without case, for qsort.
 */
static int tr_cmp(const void *a, const void *b)
{
    return lstrcmpiA(((const struct tr_item *)a)->name, ((const struct tr_item *)b)->name);
}

/*
 * Reads the items of the folder dir into a new array. *count gets the
 * number of items. Returns NULL if the applet cannot read the folder
 * or if the folder is empty. The caller releases the array with nb_free().
 */
static struct tr_item *tr_read(const char *dir, int *count)
{
    char spec[MAX_PATH * 2];
    WIN32_FIND_DATAA fd;
    HANDLE h;
    struct tr_item *items = NULL;
    int n = 0, cap = 0;

    *count = 0;
    sprintf(spec, "%s\\*", dir);
    h = FindFirstFileA(spec, &fd);
    if (h == INVALID_HANDLE_VALUE)
        return NULL;
    do {
        BOOL is_dir = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        if (strcmp(fd.cFileName, ".") == 0 || strcmp(fd.cFileName, "..") == 0)
            continue;
        if (!tr.all && (fd.dwFileAttributes & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM)))
            continue;
        if (!is_dir && (tr.dirs_only || !nb_contains(fd.cFileName, tr.pattern)))
            continue;
        if (n == cap) {
            struct tr_item *bigger;
            cap = cap ? cap * 2 : 64;
            bigger = (struct tr_item *)nb_realloc(items, (size_t)cap * sizeof *items);
            if (bigger == NULL)
                break;
            items = bigger;
        }
        lstrcpynA(items[n].name, fd.cFileName, MAX_PATH);
        items[n].dir = is_dir;
        items[n].size = ((ULONGLONG)fd.nFileSizeHigh << 32) | fd.nFileSizeLow;
        n++;
    } while (FindNextFileA(h, &fd));
    FindClose(h);
    if (n > 1)
        qsort(items, (size_t)n, sizeof *items, tr_cmp);
    *count = n;
    return items;
}

/*
 * Writes the tree below the folder dir. level is the depth of the
 * items of dir, from 0.
 */
static void tr_walk(const char *dir, int level)
{
    struct tr_item *items;
    int n, i, k;

    if (tr.max_level && (unsigned long)level >= tr.max_level)
        return;
    if (level >= TR_MAX_DEPTH)
        return;
    items = tr_read(dir, &n);
    for (i = 0; i < n; i++) {
        char path[MAX_PATH * 2];

        tr.last[level] = i == n - 1;
        for (k = 0; k < level; k++)
            fputs(tr.last[k] ? "    " : "|   ", stdout);
        fputs(tr.last[level] ? "`-- " : "|-- ", stdout);
        sprintf(path, "%s\\%s", dir, items[i].name);
        if (tr.sizes && !items[i].dir) {
            char s[32];
            printf("[%12s]  ", nb_format_u64(items[i].size, s, FALSE));
        }
        printf("%s\n", tr.full ? path : items[i].name);
        if (items[i].dir) {
            tr.ndirs++;
            tr_walk(path, level + 1);
        } else {
            tr.nfiles++;
        }
    }
    nb_free(items);
}

/*
 * Entry function of the "tree" applet.
 */
int nb_applet_tree(int argc, char **argv)
{
    struct nb_getopt go;
    BOOL bad = FALSE;
    int c, i, rc = 0;

    memset(&go, 0, sizeof go);
    memset(&tr, 0, sizeof tr);
    tr.pattern = "";
    while ((c = nb_getopt(argc, argv, "adfsL:P:", &go)) != -1) {
        switch (c) {
        case 'a': tr.all = TRUE; break;
        case 'd': tr.dirs_only = TRUE; break;
        case 'f': tr.full = TRUE; break;
        case 's': tr.sizes = TRUE; break;
        case 'L': bad = !nb_parse_ulong(go.arg, &tr.max_level) || tr.max_level == 0; break;
        case 'P': tr.pattern = go.arg; break;
        default: bad = TRUE; break;
        }
    }
    if (bad) {
        fprintf(stderr, "Usage: tree [-a] [-d] [-f] [-s] [-L level] [-P pattern] [folder ...]\n");
        return 2;
    }
    for (i = go.index; i < argc || i == go.index; i++) {
        char dir[MAX_PATH];
        DWORD attr;
        size_t len;

        lstrcpynA(dir, i < argc ? argv[i] : ".", sizeof dir);
        len = strlen(dir);
        /* "C:\" and "dir\" lose the last backslash, except a root "\". */
        while (len > 1 && (dir[len - 1] == '\\' || dir[len - 1] == '/') && dir[len - 2] != ':')
            dir[--len] = '\0';
        if (len == 3 && dir[1] == ':' && dir[2] == '\\')
            dir[2] = '\0';
        {
            /* "C:" alone is the current folder of C:; test the root. */
            char check[MAX_PATH + 2];
            sprintf(check, "%s%s", dir, dir[0] && dir[1] == ':' && dir[2] == '\0' ? "\\" : "");
            attr = GetFileAttributesA(check);
        }
        if (attr == INVALID_FILE_ATTRIBUTES || !(attr & FILE_ATTRIBUTE_DIRECTORY)) {
            printf("%s [error opening dir]\n", i < argc ? argv[i] : ".");
            rc = 1;
            if (i >= argc)
                break;
            continue;
        }
        printf("%s\n", i < argc ? argv[i] : ".");
        tr_walk(dir, 0);
        if (i >= argc)
            break;
    }
    printf("\n%lu director%s, %lu file%s\n", tr.ndirs, tr.ndirs == 1 ? "y" : "ies", tr.nfiles,
           tr.nfiles == 1 ? "" : "s");
    return rc;
}
