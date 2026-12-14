/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * findfiles.cpp - The "findfiles" applet. Finds files by name, size,
 * date and contents.
 *
 * The functions are the same as those of SearchMyFiles.
 *
 * Usage: findfiles [-n] [-d] [-t text] [-m min] [-x max] [-a days]
 *                  [-c] folder [pattern...]
 *   -n  Do not search the subfolders.
 *   -d  Also show the folders whose name matches.
 *   -t  Show only files that contain this text (without case).
 *   -m  Show only files of this size in bytes or larger.
 *   -x  Show only files of this size in bytes or smaller.
 *   -a  Show only files changed in the last "days" days.
 *   -c  Write CSV.
 *
 * The patterns use the wildcards * and ?, for example *.txt. The
 * default pattern is *. More than one pattern is permitted.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbutil.h"

/* The options and the counters of the applet. */
struct ff_opts {
    BOOL recurse;          /* Not -n. */
    BOOL dirs;             /* -d */
    BOOL csv;              /* -c */
    const char *text;      /* -t, or NULL. */
    ULONGLONG min_size;    /* -m */
    ULONGLONG max_size;    /* -x, or ~0. */
    ULONGLONG newer;       /* -a as a FILETIME value, or 0. */
    char **patterns;       /* The patterns. */
    int npatterns;         /* The number of patterns. */
    unsigned long found;   /* The number of matches. */
    ULONGLONG total;       /* The total size of the matches. */
    char path[MAX_PATH * 2]; /* The path buffer of the search. */
};

/*
 * Returns TRUE if name matches the wildcard pattern (* and ?). The
 * comparison ignores the case of ASCII letters.
 */
static BOOL ff_match(const char *pat, const char *name)
{
    while (*pat != '\0') {
        if (*pat == '*') {
            while (*pat == '*')
                pat++;
            if (*pat == '\0')
                return TRUE;
            for (; *name != '\0'; name++) {
                if (ff_match(pat, name))
                    return TRUE;
            }
            return FALSE;
        }
        if (*name == '\0')
            return FALSE;
        if (*pat != '?') {
            char a = *pat, b = *name;
            if (a >= 'A' && a <= 'Z')
                a = (char)(a + 32);
            if (b >= 'A' && b <= 'Z')
                b = (char)(b + 32);
            if (a != b)
                return FALSE;
        }
        pat++;
        name++;
    }
    return *name == '\0';
}

/*
 * Returns TRUE if the name matches one of the patterns.
 */
static BOOL ff_name_ok(const struct ff_opts *o, const char *name)
{
    int i;

    for (i = 0; i < o->npatterns; i++) {
        /* "*.*" also matches a name without a dot, as in cmd.exe. */
        if (ff_match(o->patterns[i], name) || strcmp(o->patterns[i], "*.*") == 0)
            return TRUE;
    }
    return FALSE;
}

/*
 * Returns TRUE if the file path contains the text of -t. Reads the
 * file in blocks, and keeps the end of each block for the next one.
 * Thus the function also finds a match across two blocks.
 */
static BOOL ff_contains(const char *path, const char *text)
{
    static char buf[65536 + 256];
    size_t n = strlen(text), keep = 0;
    DWORD got, i;
    HANDLE h;
    BOOL found = FALSE;

    if (n == 0 || n > 255)
        return n == 0;
    h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING,
                    FILE_FLAG_SEQUENTIAL_SCAN, NULL);
    if (h == INVALID_HANDLE_VALUE)
        return FALSE;
    while (!found && ReadFile(h, buf + keep, 65536, &got, NULL) && got > 0) {
        DWORD end = (DWORD)keep + got;
        for (i = 0; i + n <= end && !found; i++) {
            size_t k;
            for (k = 0; k < n; k++) {
                char a = buf[i + k], b = text[k];
                if (a >= 'A' && a <= 'Z')
                    a = (char)(a + 32);
                if (b >= 'A' && b <= 'Z')
                    b = (char)(b + 32);
                if (a != b)
                    break;
            }
            found = k == n;
        }
        keep = n - 1 < end ? n - 1 : end;
        memmove(buf, buf + end - keep, keep);
    }
    CloseHandle(h);
    return found;
}

/*
 * Writes one match.
 */
static void ff_show(struct ff_opts *o, const WIN32_FIND_DATAA *fd, ULONGLONG size)
{
    char when[32], size_text[32], attr[8];
    BOOL dir = (fd->dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
    int n = 0;

    nb_format_filetime(&fd->ftLastWriteTime, when);
    if (dir)
        lstrcpyA(size_text, "<DIR>");
    else
        nb_format_u64(size, size_text, !o->csv);
    if (fd->dwFileAttributes & FILE_ATTRIBUTE_READONLY)
        attr[n++] = 'R';
    if (fd->dwFileAttributes & FILE_ATTRIBUTE_HIDDEN)
        attr[n++] = 'H';
    if (fd->dwFileAttributes & FILE_ATTRIBUTE_SYSTEM)
        attr[n++] = 'S';
    if (fd->dwFileAttributes & FILE_ATTRIBUTE_ARCHIVE)
        attr[n++] = 'A';
    if (fd->dwFileAttributes & FILE_ATTRIBUTE_COMPRESSED)
        attr[n++] = 'C';
    attr[n] = '\0';
    o->found++;
    o->total += size;
    if (o->csv) {
        nb_csv_field(o->path, FALSE);
        nb_csv_field(size_text, FALSE);
        nb_csv_field(when, FALSE);
        nb_csv_field(attr, TRUE);
    } else {
        printf("%-19s %16s %-5s %s\n", when, size_text, attr, o->path);
    }
}

/*
 * Searches the folder at o->path (without a final backslash). len is
 * the length of o->path.
 */
static void ff_search(struct ff_opts *o, size_t len)
{
    WIN32_FIND_DATAA fd;
    HANDLE h;

    if (len + 3 >= sizeof o->path)
        return;
    lstrcpyA(o->path + len, "\\*");
    h = FindFirstFileA(o->path, &fd);
    o->path[len] = '\0';
    if (h == INVALID_HANDLE_VALUE)
        return;
    do {
        size_t nlen = strlen(fd.cFileName);
        BOOL dir = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        ULONGLONG size = ((ULONGLONG)fd.nFileSizeHigh << 32) | fd.nFileSizeLow;
        ULONGLONG mtime =
            ((ULONGLONG)fd.ftLastWriteTime.dwHighDateTime << 32) | fd.ftLastWriteTime.dwLowDateTime;

        if (strcmp(fd.cFileName, ".") == 0 || strcmp(fd.cFileName, "..") == 0)
            continue;
        if (len + 1 + nlen >= sizeof o->path)
            continue;
        o->path[len] = '\\';
        lstrcpyA(o->path + len + 1, fd.cFileName);
        if (ff_name_ok(o, fd.cFileName) && (mtime >= o->newer)) {
            if (dir) {
                if (o->dirs && o->text == NULL)
                    ff_show(o, &fd, 0);
            } else if (size >= o->min_size && size <= o->max_size &&
                       (o->text == NULL || ff_contains(o->path, o->text))) {
                ff_show(o, &fd, size);
            }
        }
        /* Do not follow junctions and links, which can make loops. */
        if (dir && o->recurse && !(fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT))
            ff_search(o, len + 1 + nlen);
        o->path[len] = '\0';
    } while (FindNextFileA(h, &fd));
    FindClose(h);
}

/*
 * Writes the usage text to standard error.
 */
static void ff_usage(void)
{
    fprintf(stderr, "Usage: findfiles [-n] [-d] [-t text] [-m min] [-x max] [-a days] [-c]\n"
                    "                 folder [pattern...]\n"
                    "  -n  Do not search the subfolders.\n"
                    "  -d  Also show the folders whose name matches.\n"
                    "  -t  Show only files that contain this text.\n"
                    "  -m  Show only files of this size in bytes or larger.\n"
                    "  -x  Show only files of this size in bytes or smaller.\n"
                    "  -a  Show only files changed in the last \"days\" days.\n"
                    "  -c  Write CSV.\n");
}

/*
 * Entry function of the "findfiles" applet.
 */
int nb_applet_findfiles(int argc, char **argv)
{
    static struct ff_opts o;
    static char *all[] = {(char *)"*"};
    struct nb_getopt go;
    unsigned long n;
    char size_text[32];
    BOOL bad = FALSE;
    size_t len;
    int c;

    memset(&o, 0, sizeof o);
    o.recurse = TRUE;
    o.max_size = ~(ULONGLONG)0;
    memset(&go, 0, sizeof go);
    while ((c = nb_getopt(argc, argv, "ndt:m:x:a:c", &go)) != -1) {
        if (c == 'n')
            o.recurse = FALSE;
        else if (c == 'd')
            o.dirs = TRUE;
        else if (c == 'c')
            o.csv = TRUE;
        else if (c == 't')
            o.text = go.arg;
        else if (c == 'm' && nb_parse_ulong(go.arg, &n))
            o.min_size = n;
        else if (c == 'x' && nb_parse_ulong(go.arg, &n))
            o.max_size = n;
        else if (c == 'a' && nb_parse_ulong(go.arg, &n))
            o.newer = nb_now() - (ULONGLONG)n * 864000000000ULL;
        else
            bad = TRUE;
    }
    if (bad || go.index >= argc) {
        ff_usage();
        return 2;
    }
    lstrcpynA(o.path, argv[go.index], sizeof o.path);
    len = strlen(o.path);
    while (len > 0 && (o.path[len - 1] == '\\' || o.path[len - 1] == '/'))
        o.path[--len] = '\0';
    if (len == 2 && o.path[1] == ':') {
        /* "C:" means the root of C:, not the current folder of C:. */
    } else if (GetFileAttributesA(len > 0 ? o.path : "\\") == INVALID_FILE_ATTRIBUTES) {
        nb_win_error("findfiles", argv[go.index], GetLastError());
        return 1;
    }
    o.patterns = go.index + 1 < argc ? argv + go.index + 1 : all;
    o.npatterns = go.index + 1 < argc ? argc - go.index - 1 : 1;

    if (o.csv)
        printf("\"Path\",\"Size\",\"Modified\",\"Attributes\"\n");
    ff_search(&o, len);
    if (!o.csv)
        printf("\n%lu matches, %s bytes\n", o.found, nb_format_u64(o.total, size_text, TRUE));
    return o.found > 0 ? 0 : 1;
}
