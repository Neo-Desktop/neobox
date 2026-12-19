/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * rename.cpp - The "rename" applet. Renames many files and folders
 * with a search text or a regular expression, as PowerRename does.
 *
 * Usage: rename [-r] [-i] [-a] [-p name|ext|all] [-c upper|lower|title]
 *               [-t files|dirs|all] [-s] [-n | -y] search replace path...
 *   -r  search is a regular expression. In replace, $0 to $9 give the
 *       groups.
 *   -i  Ignore the case of letters.
 *   -a  Replace all matches. The default is the first match only.
 *   -p  The part of the name to change: the name without the
 *       extension, the extension, or all (the default).
 *   -c  Change the case of the new part: upper, lower or title.
 *   -t  Rename only files, only folders, or both (the default).
 *   -s  With a wildcard path, also look in the subfolders.
 *   -n  Show the new names only. Do not rename.
 *   -y  Do not ask first.
 *
 * In replace, ${} gives a counter. ${start=N,increment=N,padding=N}
 * sets its start (default 0), its step (default 1) and its minimum
 * number of digits.
 *
 * The applet shows the old and the new names first. Without -y, it
 * then asks for "yes".
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbregex.h"
#include "../lib/nbutil.h"

#define RN_PART_ALL 0
#define RN_PART_NAME 1
#define RN_PART_EXT 2

/* One file or folder to rename. */
struct rn_item {
    char path[MAX_PATH];     /* The full path now. */
    char newname[MAX_PATH];  /* The new name (no folder), or empty. */
    int depth;               /* The number of backslashes in path. */
    BOOL dir;                /* TRUE for a folder. */
};

/* The settings and the item list. */
static struct {
    struct nb_regex *re;     /* The compiled search. */
    const char *replace;     /* The replace text. */
    BOOL all;                /* -a */
    int part;                /* RN_PART_* */
    char case_mode;          /* 'u', 'l', 't' or 0. */
    char types;              /* 'f', 'd' or 0 for both. */
    BOOL recurse;            /* -s */
    struct rn_item *items;   /* The items. */
    int count, cap;          /* Number and capacity of items. */
    long counter;            /* The next ${} value. */
} rn;

/*
 * Adds an item. Returns FALSE if there is not sufficient memory.
 */
static BOOL rn_add(const char *path, BOOL dir)
{
    struct rn_item *it;
    const char *p;

    if ((rn.types == 'f' && dir) || (rn.types == 'd' && !dir))
        return TRUE;
    if (rn.count == rn.cap) {
        int cap = rn.cap ? rn.cap * 2 : 64;
        void *n = nb_realloc(rn.items, cap * sizeof *rn.items);
        if (n == NULL)
            return FALSE;
        rn.items = (struct rn_item *)n;
        rn.cap = cap;
    }
    it = &rn.items[rn.count++];
    memset(it, 0, sizeof *it);
    lstrcpynA(it->path, path, sizeof it->path);
    it->dir = dir;
    for (p = path; *p != '\0'; p++)
        if (*p == '\\' || *p == '/')
            it->depth++;
    return TRUE;
}

/*
 * Adds the items in folder dir that match the wildcard pattern. With
 * -s, also looks in the subfolders. Returns FALSE if there is not
 * sufficient memory.
 */
static BOOL rn_glob(const char *dir, const char *pattern)
{
    WIN32_FIND_DATAA fd;
    char spec[MAX_PATH], full[MAX_PATH];
    HANDLE h;
    BOOL ok = TRUE;

    _snprintf(spec, sizeof spec, "%s%s", dir, pattern);
    spec[sizeof spec - 1] = '\0';
    h = FindFirstFileA(spec, &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (strcmp(fd.cFileName, ".") == 0 || strcmp(fd.cFileName, "..") == 0)
                continue;
            _snprintf(full, sizeof full, "%s%s", dir, fd.cFileName);
            full[sizeof full - 1] = '\0';
            ok = rn_add(full, (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0);
        } while (ok && FindNextFileA(h, &fd));
        FindClose(h);
    }
    if (!ok || !rn.recurse)
        return ok;
    _snprintf(spec, sizeof spec, "%s*", dir);
    spec[sizeof spec - 1] = '\0';
    h = FindFirstFileA(spec, &fd);
    if (h == INVALID_HANDLE_VALUE)
        return TRUE;
    do {
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || strcmp(fd.cFileName, ".") == 0 ||
            strcmp(fd.cFileName, "..") == 0)
            continue;
        _snprintf(full, sizeof full, "%s%s\\", dir, fd.cFileName);
        full[sizeof full - 1] = '\0';
        ok = rn_glob(full, pattern);
    } while (ok && FindNextFileA(h, &fd));
    FindClose(h);
    return ok;
}

/*
 * Adds the items of one path argument. A path with * or ? is a
 * wildcard. Returns FALSE if the path does not exist or memory is
 * not sufficient.
 */
static BOOL rn_collect(const char *arg)
{
    char dir[MAX_PATH];
    const char *name = arg, *p;
    DWORD attr;

    for (p = arg; *p != '\0'; p++)
        if (*p == '\\' || *p == '/' || *p == ':')
            name = p + 1;
    if (strpbrk(name, "*?") != NULL) {
        lstrcpynA(dir, arg, (int)(name - arg) + 1);
        return rn_glob(dir, name);
    }
    attr = GetFileAttributesA(arg);
    if (attr == INVALID_FILE_ATTRIBUTES) {
        fprintf(stderr, "rename: %s does not exist\n", arg);
        return FALSE;
    }
    return rn_add(arg, (attr & FILE_ATTRIBUTE_DIRECTORY) != 0);
}

/*
 * Makes the replace text for one item: changes each ${...} counter to
 * its value and each ${N} group to $N. Moves the counter.
 */
static void rn_expand(char *out, int size)
{
    const char *r = rn.replace;
    long start = 0, step = 1, value;
    int pad = 0, o = 0;
    BOOL used = FALSE;

    /* The first counter sets the parameters for all counters. */
    {
        const char *c = strstr(r, "${");
        while (c != NULL && c[2] >= '0' && c[2] <= '9')
            c = strstr(c + 2, "${");
        if (c != NULL) {
            const char *e = strchr(c, '}');
            const char *k;
            for (k = c + 2; e != NULL && k < e; k++) {
                if (_strnicmp(k, "start=", 6) == 0)
                    start = strtol(k + 6, NULL, 10);
                else if (_strnicmp(k, "increment=", 10) == 0)
                    step = strtol(k + 10, NULL, 10);
                else if (_strnicmp(k, "padding=", 8) == 0)
                    pad = (int)strtol(k + 8, NULL, 10);
            }
        }
    }
    value = start + rn.counter * step;
    while (*r != '\0' && o + 24 < size) {
        const char *e;
        if (r[0] == '$' && r[1] == '{' && (e = strchr(r, '}')) != NULL) {
            if (r[2] >= '0' && r[2] <= '9' && e == r + 3) {
                out[o++] = '$';
                out[o++] = r[2];
            } else {
                o += sprintf(out + o, "%0*ld", pad > 20 ? 20 : pad, value);
                used = TRUE;
            }
            r = e + 1;
            continue;
        }
        out[o++] = *r++;
    }
    out[o] = '\0';
    if (used)
        rn.counter++;
}

/*
 * Changes the case of text: 'u' upper, 'l' lower, 't' title case.
 */
static void rn_case(char *text)
{
    BOOL start = TRUE;

    if (rn.case_mode == 'u') {
        CharUpperA(text);
    } else if (rn.case_mode == 'l') {
        CharLowerA(text);
    } else if (rn.case_mode == 't') {
        for (; *text != '\0'; text++) {
            char one[2] = {*text, '\0'};
            if (start)
                CharUpperA(one);
            else
                CharLowerA(one);
            *text = one[0];
            start = *text == ' ' || *text == '-' || *text == '_' || *text == '.';
        }
    }
}

/*
 * Makes the new name of an item in it->newname. Leaves it empty if the
 * name does not change. Returns -1 if the step limit of the regular
 * expression stopped the search.
 */
static int rn_new_name(struct rn_item *it)
{
    char name[MAX_PATH], part[MAX_PATH], result[MAX_PATH * 2], repl[MAX_PATH * 2];
    const char *base = it->path, *p;
    char *dot;
    int n;

    for (p = it->path; *p != '\0'; p++)
        if ((*p == '\\' || *p == '/' || *p == ':') && p[1] != '\0')
            base = p + 1;
    lstrcpynA(name, base, sizeof name);
    n = lstrlenA(name);
    if (n > 0 && (name[n - 1] == '\\' || name[n - 1] == '/'))
        name[n - 1] = '\0';
    dot = it->dir ? NULL : strrchr(name, '.');
    if (dot == name)
        dot = NULL;
    if (rn.part == RN_PART_NAME && dot != NULL)
        lstrcpynA(part, name, (int)(dot - name) + 1);
    else if (rn.part == RN_PART_EXT)
        lstrcpynA(part, dot != NULL ? dot + 1 : "", sizeof part);
    else
        lstrcpynA(part, name, sizeof part);
    if (rn.part == RN_PART_EXT && dot == NULL)
        return 0;
    rn_expand(repl, sizeof repl);
    n = nb_regex_replace(rn.re, part, repl, rn.all, result, sizeof result);
    if (n < 0)
        return -1;
    if (n == 0)
        return 0;
    rn_case(result);
    if (rn.part == RN_PART_NAME && dot != NULL)
        _snprintf(it->newname, sizeof it->newname, "%s%s", result, dot);
    else if (rn.part == RN_PART_EXT)
        _snprintf(it->newname, sizeof it->newname, "%.*s.%s", (int)(dot - name), name, result);
    else
        lstrcpynA(it->newname, result, sizeof it->newname);
    it->newname[sizeof it->newname - 1] = '\0';
    if (strcmp(it->newname, name) == 0 || it->newname[0] == '\0' ||
        strpbrk(it->newname, "\\/:*?\"<>|") != NULL)
        it->newname[0] = '\0';
    return 1;
}

/*
 * Makes the new full path of an item from its folder and new name.
 */
static void rn_target(const struct rn_item *it, char *out)
{
    const char *base = it->path, *p;

    for (p = it->path; *p != '\0'; p++)
        if ((*p == '\\' || *p == '/' || *p == ':') && p[1] != '\0')
            base = p + 1;
    _snprintf(out, MAX_PATH, "%.*s%s", (int)(base - it->path), it->path, it->newname);
    out[MAX_PATH - 1] = '\0';
}

/*
 * Compares two items for qsort: deeper paths first, so that the
 * applet renames the contents of a folder before the folder.
 */
static int rn_compare(const void *a, const void *b)
{
    return ((const struct rn_item *)b)->depth - ((const struct rn_item *)a)->depth;
}

/*
 * Writes the usage text to standard error.
 */
static void rn_usage(void)
{
    fprintf(stderr,
            "Usage: rename [-r] [-i] [-a] [-p name|ext|all] [-c upper|lower|title]\n"
            "              [-t files|dirs|all] [-s] [-n | -y] search replace path...\n"
            "  -r regular expression  -i ignore case  -a all matches  -s subfolders\n"
            "  -n show only           -y do not ask   ${} or ${start=1,padding=3} counter\n");
}

/*
 * Entry function of the "rename" applet.
 */
int nb_applet_rename(int argc, char **argv)
{
    struct nb_getopt go;
    const char *error = NULL;
    unsigned flags = NB_RE_LITERAL;
    BOOL preview = FALSE, yes = FALSE;
    int c, i, changes = 0, done = 0, failed = 0;

    memset(&go, 0, sizeof go);
    memset(&rn, 0, sizeof rn);
    while ((c = nb_getopt(argc, argv, "riap:c:t:sny", &go)) != -1) {
        switch (c) {
        case 'r': flags &= ~NB_RE_LITERAL; break;
        case 'i': flags |= NB_RE_ICASE; break;
        case 'a': rn.all = TRUE; break;
        case 'p':
            if (lstrcmpiA(go.arg, "name") == 0)
                rn.part = RN_PART_NAME;
            else if (lstrcmpiA(go.arg, "ext") == 0)
                rn.part = RN_PART_EXT;
            else if (lstrcmpiA(go.arg, "all") != 0)
                c = '?';
            break;
        case 'c':
            rn.case_mode = (char)(go.arg[0] | 0x20);
            if (strchr("ult", rn.case_mode) == NULL || rn.case_mode == 0)
                c = '?';
            break;
        case 't':
            rn.types = (char)(go.arg[0] | 0x20);
            if (rn.types == 'a')
                rn.types = 0;
            else if (rn.types != 'f' && rn.types != 'd')
                c = '?';
            break;
        case 's': rn.recurse = TRUE; break;
        case 'n': preview = TRUE; break;
        case 'y': yes = TRUE; break;
        default: c = '?'; break;
        }
        if (c == '?') {
            rn_usage();
            return 2;
        }
    }
    if (argc - go.index < 3 || argv[go.index][0] == '\0') {
        rn_usage();
        return 2;
    }
    rn.re = nb_regex_compile(argv[go.index], flags, &error);
    if (rn.re == NULL) {
        fprintf(stderr, "rename: the search is not valid: %s\n", error);
        return 2;
    }
    rn.replace = argv[go.index + 1];
    for (i = go.index + 2; i < argc; i++) {
        if (!rn_collect(argv[i])) {
            nb_regex_free(rn.re);
            nb_free(rn.items);
            return 1;
        }
    }
    for (i = 0; i < rn.count; i++) {
        if (rn_new_name(&rn.items[i]) < 0) {
            fprintf(stderr, "rename: the regular expression takes too long\n");
            nb_regex_free(rn.re);
            nb_free(rn.items);
            return 1;
        }
        if (rn.items[i].newname[0] != '\0') {
            printf("%s -> %s\n", rn.items[i].path, rn.items[i].newname);
            changes++;
        }
    }
    if (changes == 0) {
        printf("No names change.\n");
    } else if (!preview && (yes || (fprintf(stderr, "rename: rename %d items?\n", changes),
                                    nb_confirm_yes()))) {
        qsort(rn.items, rn.count, sizeof *rn.items, rn_compare);
        for (i = 0; i < rn.count; i++) {
            char target[MAX_PATH];
            struct rn_item *it = &rn.items[i];
            if (it->newname[0] == '\0')
                continue;
            rn_target(it, target);
            /* A change of case only is not a collision. */
            if (lstrcmpiA(target, it->path) != 0 &&
                GetFileAttributesA(target) != INVALID_FILE_ATTRIBUTES) {
                fprintf(stderr, "rename: %s exists; %s keeps its name\n", target, it->path);
                failed++;
            } else if (!MoveFileA(it->path, target)) {
                nb_win_error("rename", it->path, GetLastError());
                failed++;
            } else {
                done++;
            }
        }
        printf("Renamed %d of %d items.\n", done, changes);
    }
    nb_regex_free(rn.re);
    nb_free(rn.items);
    return failed > 0 ? 1 : 0;
}
