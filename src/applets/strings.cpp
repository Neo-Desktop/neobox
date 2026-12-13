/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * strings.cpp - The "strings" applet. Finds text in binary files.
 *
 * The functions are the same as those of Strings.
 *
 * Usage: strings [-a | -u] [-n length] [-o] [-s] [file | pattern ...]
 *   -a         Find only ASCII text.
 *   -u         Find only UTF-16 (little-endian) text.
 *   -n length  Minimum length of a string. The default is 3.
 *   -o         Write the file offset before each string.
 *   -s         Also search the subdirectories.
 *
 * Without a file, the applet reads standard input. A file name can
 * have the wildcards "*" and "?".
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbutil.h"

#define STR_BUF 4096

/* State of one string search (ASCII, or UTF-16 at one byte parity). */
struct str_run {
    char buf[STR_BUF]; /* Characters of the current string. */
    size_t len;        /* Number of characters in buf. */
    ULONGLONG start;   /* File offset of the first character. */
    BOOL open;         /* TRUE if part of the string is written. */
};

/* Options of the applet. */
struct str_opts {
    BOOL ascii;      /* Find ASCII text. */
    BOOL unicode;    /* Find UTF-16 text. */
    size_t min;      /* Minimum length. */
    BOOL offsets;    /* Write offsets. */
    BOOL recurse;    /* Search subdirectories. */
    BOOL prefix;     /* Write the file name before each string. */
    const char *cur; /* Name of the current file. */
};

/*
 * Writes the usage text to standard error.
 */
static void str_usage(void)
{
    fprintf(stderr,
            "Usage: strings [-a | -u] [-n length] [-o] [-s] [file | pattern ...]\n"
            "  -a         Find only ASCII text.\n"
            "  -u         Find only UTF-16 text.\n"
            "  -n length  Minimum length of a string (default 3).\n"
            "  -o         Write the file offset of each string.\n"
            "  -s         Also search the subdirectories.\n");
}

/*
 * Returns TRUE if the byte is a printable ASCII character or a tab.
 */
static BOOL str_printable(unsigned char c)
{
    return (c >= 0x20 && c < 0x7f) || c == '\t';
}

/*
 * Writes the file name and the offset in front of a string, as the
 * options tell.
 */
static void str_header(const struct str_opts *o, ULONGLONG start)
{
    char num[32];

    if (o->prefix)
        printf("%s: ", o->cur);
    if (o->offsets)
        printf("%s: ", nb_format_u64(start, num, FALSE));
}

/*
 * Adds one character to a run. Writes the run if its buffer is full
 * and the run is long sufficiently.
 */
static void str_add(const struct str_opts *o, struct str_run *r, char c,
                    ULONGLONG off)
{
    if (r->len == 0 && !r->open)
        r->start = off;
    r->buf[r->len++] = c;
    if (r->len == STR_BUF) {
        if (!r->open)
            str_header(o, r->start);
        fwrite(r->buf, 1, r->len, stdout);
        r->len = 0;
        r->open = TRUE;
    }
}

/*
 * Ends a run. Writes it if it is long sufficiently, then clears it.
 */
static void str_end(const struct str_opts *o, struct str_run *r)
{
    if (r->open) {
        fwrite(r->buf, 1, r->len, stdout);
        fputc('\n', stdout);
    } else if (r->len >= o->min) {
        str_header(o, r->start);
        fwrite(r->buf, 1, r->len, stdout);
        fputc('\n', stdout);
    }
    r->len = 0;
    r->open = FALSE;
}

/*
 * Searches the data of an open file handle. Returns 0, or a Windows
 * error code if a read fails.
 */
static DWORD str_scan(struct str_opts *o, HANDLE h)
{
    static unsigned char data[65536];
    static struct str_run ascii, wide[2];
    ULONGLONG off = 0;
    unsigned char prev = 0;
    BOOL have_prev = FALSE;
    DWORD got, i, err = 0;

    memset(&ascii, 0, sizeof ascii);
    memset(wide, 0, sizeof wide);
    for (;;) {
        if (!ReadFile(h, data, sizeof data, &got, NULL)) {
            err = GetLastError();
            if (err == ERROR_BROKEN_PIPE)
                err = 0;
            break;
        }
        if (got == 0)
            break;
        for (i = 0; i < got; i++, off++) {
            unsigned char c = data[i];
            if (o->ascii) {
                if (str_printable(c))
                    str_add(o, &ascii, (char)c, off);
                else
                    str_end(o, &ascii);
            }
            if (o->unicode && have_prev) {
                /* The pair (prev, c) is one UTF-16 unit at off - 1. */
                struct str_run *r = &wide[(off - 1) & 1];
                if (c == 0 && str_printable(prev))
                    str_add(o, r, (char)prev, off - 1);
                else
                    str_end(o, r);
            }
            prev = c;
            have_prev = TRUE;
        }
    }
    str_end(o, &ascii);
    str_end(o, &wide[0]);
    str_end(o, &wide[1]);
    return err;
}

/*
 * Searches one file. Returns TRUE if the applet could read it.
 */
static BOOL str_file(struct str_opts *o, const char *path)
{
    HANDLE h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                           NULL, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, NULL);
    DWORD err;

    if (h == INVALID_HANDLE_VALUE) {
        nb_win_error("strings", path, GetLastError());
        return FALSE;
    }
    o->cur = path;
    err = str_scan(o, h);
    CloseHandle(h);
    if (err != 0) {
        nb_win_error("strings", path, err);
        return FALSE;
    }
    return TRUE;
}

/*
 * Searches all files that agree with the pattern in the directory dir
 * (dir ends with a backslash or is empty). With -s, it also searches
 * the subdirectories. Returns the number of files that it could not
 * read. *found is increased for each file that agrees.
 */
static int str_walk(struct str_opts *o, const char *dir, const char *pattern,
                    int *found)
{
    WIN32_FIND_DATAA fd;
    char path[MAX_PATH * 2];
    HANDLE f;
    int bad = 0;

    if (strlen(dir) + strlen(pattern) >= sizeof path)
        return 0;
    sprintf(path, "%s%s", dir, pattern);
    f = FindFirstFileA(path, &fd);
    if (f != INVALID_HANDLE_VALUE) {
        do {
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
                continue;
            if (strlen(dir) + strlen(fd.cFileName) >= sizeof path)
                continue;
            sprintf(path, "%s%s", dir, fd.cFileName);
            (*found)++;
            if (!str_file(o, path))
                bad++;
        } while (FindNextFileA(f, &fd));
        FindClose(f);
    }
    if (!o->recurse)
        return bad;
    if (strlen(dir) + 2 >= sizeof path)
        return bad;
    sprintf(path, "%s*", dir);
    f = FindFirstFileA(path, &fd);
    if (f == INVALID_HANDLE_VALUE)
        return bad;
    do {
        char sub[MAX_PATH * 2];
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
            continue;
        if (strcmp(fd.cFileName, ".") == 0 || strcmp(fd.cFileName, "..") == 0)
            continue;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)
            continue;
        if (strlen(dir) + strlen(fd.cFileName) + 2 >= sizeof sub)
            continue;
        sprintf(sub, "%s%s\\", dir, fd.cFileName);
        bad += str_walk(o, sub, pattern, found);
    } while (FindNextFileA(f, &fd));
    FindClose(f);
    return bad;
}

/*
 * Entry function of the "strings" applet.
 */
int nb_applet_strings(int argc, char **argv)
{
    struct str_opts o;
    struct nb_getopt st;
    unsigned long n;
    int c, i, bad = 0;

    memset(&o, 0, sizeof o);
    memset(&st, 0, sizeof st);
    o.ascii = o.unicode = TRUE;
    o.min = 3;
    while ((c = nb_getopt(argc, argv, "aun:os", &st)) != -1) {
        switch (c) {
        case 'a': o.unicode = FALSE; o.ascii = TRUE; break;
        case 'u': o.ascii = FALSE; o.unicode = TRUE; break;
        case 'n':
            if (!nb_parse_ulong(st.arg, &n) || n == 0 || n > 1000000UL) {
                fprintf(stderr, "strings: incorrect length: %s\n", st.arg);
                return 2;
            }
            o.min = n;
            break;
        case 'o': o.offsets = TRUE; break;
        case 's': o.recurse = TRUE; break;
        default:
            str_usage();
            return 2;
        }
    }
    if (st.index >= argc) {
        DWORD err;
        o.cur = "-";
        err = str_scan(&o, GetStdHandle(STD_INPUT_HANDLE));
        if (err != 0) {
            nb_win_error("strings", "standard input", err);
            return 1;
        }
        return 0;
    }
    o.prefix = o.recurse || argc - st.index > 1 ||
               strpbrk(argv[st.index], "*?") != NULL;
    for (i = st.index; i < argc; i++) {
        const char *arg = argv[i];
        const char *base = nb_base_name(arg);
        DWORD attr = GetFileAttributesA(arg);
        char dir[MAX_PATH * 2];
        int found = 0;

        if (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY)) {
            /* A directory: search all of its files. */
            size_t len = strlen(arg);
            if (len + 2 >= sizeof dir)
                continue;
            strcpy(dir, arg);
            if (len > 0 && dir[len - 1] != '\\' && dir[len - 1] != '/')
                strcat(dir, "\\");
            o.prefix = TRUE;
            bad += str_walk(&o, dir, "*", &found);
            continue;
        }
        if (strpbrk(arg, "*?") == NULL && !o.recurse) {
            if (!str_file(&o, arg))
                bad++;
            continue;
        }
        if ((size_t)(base - arg) >= sizeof dir)
            continue;
        memcpy(dir, arg, (size_t)(base - arg));
        dir[base - arg] = '\0';
        bad += str_walk(&o, dir, base, &found);
        if (found == 0) {
            fprintf(stderr, "strings: no files agree with %s\n", arg);
            bad++;
        }
    }
    return bad ? 1 : 0;
}
