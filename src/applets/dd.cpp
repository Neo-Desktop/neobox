/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * dd.cpp - The "dd" applet. Copies data between files and devices in
 * blocks, as dd does on Linux.
 *
 * Usage: dd [operand ...] [-y]
 *   if=NAME      Read from NAME. The default is standard input.
 *   of=NAME      Write to NAME. The default is standard output.
 *   bs=SIZE      Read and write SIZE bytes at a time. The default is 512.
 *   count=N      Copy only N blocks.
 *   skip=N       Skip N blocks at the start of the input.
 *   seek=N       Skip N blocks at the start of the output.
 *   conv=LIST    notrunc: do not empty the output file. noerror: go on
 *                after a read error. sync: fill each short input block
 *                with zeros to the block size.
 *   status=WHICH progress: show the progress each second. none: show
 *                nothing at the end.
 *   -y           Do not ask before writing to a disk or a volume.
 *
 * NAME is a file, "-", a Windows device (\\.\PhysicalDrive0, \\.\C:,
 * \\.\CdRom0, NUL, COM1) or a Linux-style name (/dev/zero,
 * /dev/urandom, /dev/null, /dev/sda, /dev/sr0). SIZE and N accept the
 * suffixes c (1), w (2), b (512), k or K (1024), M (1024 x 1024) and
 * G (1024 x 1024 x 1024).
 *
 * Writing to a disk or a volume destroys the data on it. The applet
 * asks first unless -y is given. To write a volume, it locks and
 * dismounts the volume. Windows refuses to write the sectors of a
 * mounted volume through \\.\PhysicalDriveN: lock each volume of the
 * disk first, or remove its drive letters. Raw devices need an
 * administrator, and the block size must be a multiple of the sector
 * size.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>
#include <winioctl.h>

#include "../applet.h"
#include "../lib/nbdev.h"
#include "../lib/nbutil.h"

#define DD_MAX_BS (64UL * 1024 * 1024)

/* The operands and the counters. */
static struct {
    const char *in_name, *out_name;
    ULONGLONG bs, count, skip, seek;
    BOOL notrunc, noerror, sync, progress, quiet, yes, have_count;
    ULONGLONG full_in, part_in, full_out, part_out, bytes;
    DWORD start;
} dd;

/*
 * Converts a number with an optional suffix (c, w, b, k, K, M, G).
 * Returns FALSE if the text is not such a number.
 */
static BOOL dd_number(const char *text, ULONGLONG *out)
{
    ULONGLONG v = 0, mul = 1;
    const char *p = text;

    if (*p < '0' || *p > '9')
        return FALSE;
    while (*p >= '0' && *p <= '9')
        v = v * 10 + (ULONGLONG)(*p++ - '0');
    switch (*p) {
    case '\0': break;
    case 'c': mul = 1; p++; break;
    case 'w': mul = 2; p++; break;
    case 'b': mul = 512; p++; break;
    case 'k': case 'K': mul = 1024; p++; break;
    case 'M': mul = 1024 * 1024; p++; break;
    case 'G': mul = 1024ULL * 1024 * 1024; p++; break;
    default: return FALSE;
    }
    if (*p != '\0')
        return FALSE;
    *out = v * mul;
    return TRUE;
}

/*
 * Reads one operand "key=value". Returns FALSE if it is not correct.
 */
static BOOL dd_operand(const char *arg)
{
    const char *eq = strchr(arg, '=');
    const char *v;
    size_t klen;

    if (eq == NULL)
        return FALSE;
    v = eq + 1;
    klen = (size_t)(eq - arg);
    if (klen == 2 && strncmp(arg, "if", 2) == 0)
        dd.in_name = v;
    else if (klen == 2 && strncmp(arg, "of", 2) == 0)
        dd.out_name = v;
    else if (klen == 2 && strncmp(arg, "bs", 2) == 0)
        return dd_number(v, &dd.bs) && dd.bs > 0 && dd.bs <= DD_MAX_BS;
    else if (klen == 5 && strncmp(arg, "count", 5) == 0)
        return (dd.have_count = dd_number(v, &dd.count));
    else if (klen == 4 && strncmp(arg, "skip", 4) == 0)
        return dd_number(v, &dd.skip);
    else if (klen == 4 && strncmp(arg, "seek", 4) == 0)
        return dd_number(v, &dd.seek);
    else if (klen == 4 && strncmp(arg, "conv", 4) == 0) {
        char list[128];
        char *tok;
        lstrcpynA(list, v, sizeof list);
        for (tok = strtok(list, ","); tok != NULL; tok = strtok(NULL, ",")) {
            if (strcmp(tok, "notrunc") == 0)
                dd.notrunc = TRUE;
            else if (strcmp(tok, "noerror") == 0)
                dd.noerror = TRUE;
            else if (strcmp(tok, "sync") == 0)
                dd.sync = TRUE;
            else
                return FALSE;
        }
    } else if (klen == 6 && strncmp(arg, "status", 6) == 0) {
        if (strcmp(v, "progress") == 0)
            dd.progress = TRUE;
        else if (strcmp(v, "none") == 0)
            dd.quiet = TRUE;
        else if (strcmp(v, "noxfer") != 0)
            return FALSE;
    } else
        return FALSE;
    return TRUE;
}

/*
 * Writes a byte count as "12345 bytes (12 MB, 11 MiB)" to standard
 * error.
 */
static void dd_print_bytes(ULONGLONG bytes)
{
    char n[32];

    fprintf(stderr, "%s bytes", nb_format_u64(bytes, n, FALSE));
    if (bytes >= 1000 * 1000)
        fprintf(stderr, " (%lu MB, %lu MiB)", (unsigned long)(bytes / 1000000),
                (unsigned long)(bytes >> 20));
    else if (bytes >= 1000)
        fprintf(stderr, " (%lu kB, %lu KiB)", (unsigned long)(bytes / 1000),
                (unsigned long)(bytes >> 10));
}

/*
 * Writes the transfer line: the bytes, the time and the speed.
 */
static void dd_print_transfer(BOOL progress)
{
    DWORD ms = GetTickCount() - dd.start;
    ULONGLONG rate = ms ? dd.bytes * 1000 / ms : 0;

    dd_print_bytes(dd.bytes);
    fprintf(stderr, " copied, %lu.%03lu s, %lu.%lu MB/s", (unsigned long)(ms / 1000),
            (unsigned long)(ms % 1000), (unsigned long)(rate / 1000000),
            (unsigned long)(rate % 1000000 / 100000));
    fprintf(stderr, progress ? "   \r" : "\n");
}

/*
 * Asks the user to confirm a write to a disk or a volume. Returns
 * TRUE if the user types "yes".
 */
static BOOL dd_confirm(const char *target, ULONGLONG size)
{
    char answer[16];

    fprintf(stderr, "dd: this writes to the device %s", target);
    if (size > 0) {
        fprintf(stderr, " (");
        dd_print_bytes(size);
        fprintf(stderr, ")");
    }
    fprintf(stderr, ".\nThe data on it will be lost. Type yes to continue: ");
    if (fgets(answer, sizeof answer, stdin) == NULL)
        return FALSE;
    return strncmp(answer, "yes", 3) == 0;
}

/*
 * Locks and dismounts the volume dev before a write. Returns TRUE on
 * success.
 */
static BOOL dd_lock_volume(struct nb_dev *dev)
{
    DWORD got;

    if (!DeviceIoControl(dev->h, FSCTL_LOCK_VOLUME, NULL, 0, NULL, 0, &got, NULL)) {
        nb_win_error("dd", "cannot lock the volume (close the programs that use it)",
                     GetLastError());
        return FALSE;
    }
    DeviceIoControl(dev->h, FSCTL_DISMOUNT_VOLUME, NULL, 0, NULL, 0, &got, NULL);
    return TRUE;
}

/*
 * Entry function of the "dd" applet.
 */
int nb_applet_dd(int argc, char **argv)
{
    struct nb_dev in, out;
    BYTE *buf;
    DWORD err, last_report;
    ULONGLONG blocks = 0;
    int i, rc = 0;

    memset(&dd, 0, sizeof dd);
    dd.bs = 512;
    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-y") == 0 || strcmp(argv[i], "/y") == 0)
            dd.yes = TRUE;
        else if (!dd_operand(argv[i])) {
            fprintf(stderr, "dd: %s is not a correct operand\n"
                            "Usage: dd [if=NAME] [of=NAME] [bs=SIZE] [count=N] [skip=N] "
                            "[seek=N]\n"
                            "          [conv=notrunc,noerror,sync] [status=progress|none] "
                            "[-y]\n",
                    argv[i]);
            return 2;
        }
    }
    if (dd.in_name == NULL)
        dd.in_name = "-";
    if (dd.out_name == NULL)
        dd.out_name = "-";

    err = nb_dev_open(dd.in_name, FALSE, FALSE, &in);
    if (err != NO_ERROR) {
        fprintf(stderr, "dd: %s: ", dd.in_name);
        nb_win_error("dd", "cannot open the input", err);
        return 1;
    }
    err = nb_dev_open(dd.out_name, TRUE, !dd.notrunc && dd.seek == 0, &out);
    if (err != NO_ERROR) {
        fprintf(stderr, "dd: %s: ", dd.out_name);
        nb_win_error("dd", "cannot open the output", err);
        nb_dev_close(&in);
        return 1;
    }
    if ((in.raw && dd.bs % in.sector) || (out.raw && dd.bs % out.sector)) {
        fprintf(stderr, "dd: bs must be a multiple of the sector size (%lu)\n",
                (unsigned long)(in.raw ? in.sector : out.sector));
        rc = 1;
        goto done;
    }
    if (out.raw) {
        if (!dd.yes && !dd_confirm(out.path, nb_dev_size(&out))) {
            fprintf(stderr, "dd: stopped; nothing was written\n");
            rc = 1;
            goto done;
        }
        if (out.is_volume && !dd_lock_volume(&out)) {
            rc = 1;
            goto done;
        }
    }
    if (!nb_dev_seek(&in, dd.skip * dd.bs, TRUE)) {
        nb_win_error("dd", "cannot skip in the input", GetLastError());
        rc = 1;
        goto done;
    }
    if (!nb_dev_seek(&out, dd.seek * dd.bs, FALSE)) {
        nb_win_error("dd", "cannot seek in the output", GetLastError());
        rc = 1;
        goto done;
    }

    /* VirtualAlloc gives the alignment that raw devices need. */
    buf = (BYTE *)VirtualAlloc(NULL, (SIZE_T)dd.bs, MEM_COMMIT, PAGE_READWRITE);
    if (buf == NULL) {
        fprintf(stderr, "dd: not sufficient memory for bs=%lu\n", (unsigned long)dd.bs);
        rc = 1;
        goto done;
    }
    dd.start = last_report = GetTickCount();
    while (!dd.have_count || blocks < dd.count) {
        DWORD got = 0, want = (DWORD)dd.bs, filled = 0;

        /* A pipe can give less than one block for each read. */
        while (filled < want) {
            if (!nb_dev_read(&in, buf + filled, want - filled, &got)) {
                nb_win_error("dd", "read error", GetLastError());
                if (!dd.noerror) {
                    rc = 1;
                    break;
                }
                got = 0;
                break;
            }
            if (got == 0)
                break;
            filled += got;
            if (in.raw || in.kind != NB_DEV_HANDLE ||
                GetFileType(in.h) == FILE_TYPE_DISK)
                break;
        }
        if (rc != 0 || filled == 0)
            break;
        if (filled == want)
            dd.full_in++;
        else
            dd.part_in++;
        if (filled < want && dd.sync) {
            memset(buf + filled, 0, want - filled);
            filled = want;
        }
        if (!nb_dev_write(&out, buf, filled)) {
            nb_win_error("dd", "write error", GetLastError());
            rc = 1;
            break;
        }
        if (filled == want)
            dd.full_out++;
        else
            dd.part_out++;
        dd.bytes += filled;
        blocks++;
        if (dd.progress && GetTickCount() - last_report >= 1000) {
            last_report = GetTickCount();
            dd_print_transfer(TRUE);
        }
    }
    VirtualFree(buf, 0, MEM_RELEASE);
    if (!dd.quiet) {
        if (dd.progress)
            fprintf(stderr, "\n");
        fprintf(stderr, "%lu+%lu records in\n%lu+%lu records out\n", (unsigned long)dd.full_in,
                (unsigned long)dd.part_in, (unsigned long)dd.full_out,
                (unsigned long)dd.part_out);
        dd_print_transfer(FALSE);
    }
done:
    nb_dev_close(&in);
    nb_dev_close(&out);
    return rc;
}
