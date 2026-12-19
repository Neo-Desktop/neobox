/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * cat.cpp - The "cat" applet. Writes files and devices to standard
 * output, one after the other, as cat does on Linux.
 *
 * Usage: cat [-n | -b] [-s] [-E] [-T] [-v] [file ...]
 *   -n  Number all lines.
 *   -b  Number the lines that are not empty.
 *   -s  Write only one empty line for a sequence of empty lines.
 *   -E  Write "$" at the end of each line.
 *   -T  Write TAB characters as "^I".
 *   -v  Write control characters as "^X", and bytes above 127 as "M-x".
 *   file  A file, "-" for standard input, a Windows device (CON, NUL,
 *         COM1, \\.\PhysicalDrive0, \\.\C:) or a Linux-style name
 *         (/dev/zero, /dev/urandom, /dev/sda, /dev/cdrom). Without a
 *         file, cat reads standard input.
 *
 * Without -n, -b, -s, -E, -T and -v, cat copies the bytes without a
 * change. Raw disks and volumes need an administrator.
 */
#include <fcntl.h>
#include <io.h>
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbdev.h"
#include "../lib/nbutil.h"

#define CAT_BUFFER (64 * 1024)

/* The options and the line state, which continues from file to file. */
static struct {
    BOOL number, nonblank, squeeze, ends, tabs, visible, plain;
    unsigned long line;
    BOOL at_start;  /* The next byte starts a line. */
    int empty_run;  /* The number of empty lines in sequence. */
    struct nb_dev out;
} ct;

/*
 * Writes one byte with the line options.
 */
static void ct_byte(BYTE b, char *out, DWORD *n)
{
    if (ct.at_start) {
        if (b == '\n') {
            ct.empty_run++;
            if (ct.squeeze && ct.empty_run > 1)
                return;
        } else {
            ct.empty_run = 0;
        }
        if (ct.number || (ct.nonblank && b != '\n'))
            *n += (DWORD)sprintf(out + *n, "%6lu\t", ++ct.line);
        ct.at_start = FALSE;
    }
    if (b == '\n') {
        if (ct.ends)
            out[(*n)++] = '$';
        out[(*n)++] = '\n';
        ct.at_start = TRUE;
    } else if (b == '\t' && ct.tabs) {
        out[(*n)++] = '^';
        out[(*n)++] = 'I';
    } else if (ct.visible && b != '\t' && (b < 32 || b >= 127)) {
        if (b >= 128) {
            out[(*n)++] = 'M';
            out[(*n)++] = '-';
            b = (BYTE)(b - 128);
        }
        if (b < 32) {
            out[(*n)++] = '^';
            out[(*n)++] = (char)(b + 64);
        } else if (b == 127) {
            out[(*n)++] = '^';
            out[(*n)++] = '?';
        } else {
            out[(*n)++] = (char)b;
        }
    } else {
        out[(*n)++] = (char)b;
    }
}

/*
 * Copies one file or device to the output. Returns FALSE on an error.
 */
static BOOL ct_file(const char *name, BYTE *buf, char *obuf)
{
    struct nb_dev in;
    DWORD err = nb_dev_open(name, FALSE, FALSE, &in), got;
    BOOL ok = TRUE;

    if (err != NO_ERROR) {
        fprintf(stderr, "cat: %s: ", name);
        nb_win_error("cat", "cannot open", err);
        return FALSE;
    }
    for (;;) {
        if (!nb_dev_read(&in, buf, CAT_BUFFER, &got)) {
            nb_win_error("cat", name, GetLastError());
            ok = FALSE;
            break;
        }
        if (got == 0)
            break;
        if (ct.plain) {
            if (!nb_dev_write(&ct.out, buf, got)) {
                ok = FALSE;
                break;
            }
        } else {
            DWORD i, n = 0;
            for (i = 0; i < got; i++) {
                ct_byte(buf[i], obuf, &n);
                /* A byte gives at most 4 characters, a line number 7. */
                if (n > CAT_BUFFER * 2) {
                    nb_dev_write(&ct.out, obuf, n);
                    n = 0;
                }
            }
            if (n > 0 && !nb_dev_write(&ct.out, obuf, n)) {
                ok = FALSE;
                break;
            }
        }
    }
    nb_dev_close(&in);
    return ok;
}

/*
 * Entry function of the "cat" applet.
 */
int nb_applet_cat(int argc, char **argv)
{
    struct nb_getopt go;
    BYTE *buf;
    char *obuf;
    BOOL bad = FALSE;
    int c, i, rc = 0;

    memset(&go, 0, sizeof go);
    memset(&ct, 0, sizeof ct);
    while ((c = nb_getopt(argc, argv, "nbsETvA", &go)) != -1) {
        switch (c) {
        case 'n': ct.number = TRUE; break;
        case 'b': ct.nonblank = TRUE; break;
        case 's': ct.squeeze = TRUE; break;
        case 'E': ct.ends = TRUE; break;
        case 'T': ct.tabs = TRUE; break;
        case 'v': ct.visible = TRUE; break;
        case 'A': ct.visible = ct.ends = ct.tabs = TRUE; break;
        default: bad = TRUE; break;
        }
    }
    if (bad) {
        fprintf(stderr, "Usage: cat [-n | -b] [-s] [-E] [-T] [-v] [-A] [file ...]\n"
                        "  -n  Number all lines.     -b  Number the lines that are not empty.\n"
                        "  -s  One empty line only.  -E  Write $ at each line end.\n"
                        "  -T  Write TAB as ^I.      -v  Show control characters.\n"
                        "  -A  The same as -vET.\n"
                        "file: a file, -, CON, NUL, COM1, \\\\.\\PhysicalDrive0, \\\\.\\C:,\n"
                        "      /dev/zero, /dev/urandom, /dev/sda, /dev/cdrom\n");
        return 2;
    }
    if (ct.nonblank)
        ct.number = FALSE;
    ct.plain = !ct.number && !ct.nonblank && !ct.squeeze && !ct.ends && !ct.tabs && !ct.visible;
    ct.at_start = TRUE;
    fflush(stdout);
    nb_dev_open("-", TRUE, FALSE, &ct.out);
    /* Raw devices need aligned memory: VirtualAlloc gives it. */
    buf = (BYTE *)VirtualAlloc(NULL, CAT_BUFFER, MEM_COMMIT, PAGE_READWRITE);
    obuf = (char *)nb_alloc(CAT_BUFFER * 2 + 64);
    if (buf == NULL || obuf == NULL) {
        fprintf(stderr, "cat: not sufficient memory\n");
        return 1;
    }
    if (go.index >= argc) {
        if (!ct_file("-", buf, obuf))
            rc = 1;
    }
    for (i = go.index; i < argc; i++)
        if (!ct_file(argv[i], buf, obuf))
            rc = 1;
    VirtualFree(buf, 0, MEM_RELEASE);
    nb_free(obuf);
    return rc;
}
