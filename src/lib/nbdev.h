/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * nbdev.h - Opens files and devices by name for the "cat" and "dd"
 * applets. The names can be Windows names (C:\x.txt, CON, NUL, COM1,
 * \\.\PhysicalDrive0, \\.\C:, \\.\CdRom0) or Linux-style names:
 *
 *   -, /dev/stdin, /dev/stdout   Standard input or output.
 *   /dev/null                    NUL.
 *   /dev/zero                    Endless zero bytes (read only).
 *   /dev/random, /dev/urandom    Endless random bytes (read only).
 *   /dev/sda, /dev/sdb, ...      \\.\PhysicalDrive0, 1, ...
 *   /dev/sda1 ...                Not supported: use \\.\C: (the volume).
 *   /dev/cdrom, /dev/sr0 ...     \\.\CdRom0, 1, ...
 *   /dev/fd0, /dev/fd1           \\.\A:, \\.\B:
 */
#ifndef NBDEV_H
#define NBDEV_H

#include <windows.h>

/* The kinds of an open device. */
enum nb_dev_kind {
    NB_DEV_HANDLE, /* A file, a pipe, the console or a Windows device. */
    NB_DEV_ZERO,   /* /dev/zero. */
    NB_DEV_RANDOM  /* /dev/random and /dev/urandom. */
};

/* An open file or device. */
struct nb_dev {
    enum nb_dev_kind kind;
    HANDLE h;
    BOOL owned;     /* TRUE if nb_dev_close closes the handle. */
    BOOL raw;       /* TRUE for a disk, a volume or a CD: sector access. */
    BOOL is_volume; /* TRUE for \\.\X: (a volume with a drive letter). */
    DWORD sector;   /* The sector size of a raw device, else 1. */
    ULONG_PTR crypt; /* The crypto provider for /dev/random. */
    char path[MAX_PATH]; /* The Windows name after the conversion. */
};

/*
 * Converts a Linux-style name into the Windows name in out (size
 * bytes). Copies other names. Returns FALSE if the Linux-style name is
 * not supported.
 */
BOOL nb_dev_windows_name(const char *name, char *out, size_t size);

/*
 * Opens name for reading (write is FALSE) or writing. When the caller
 * opens a file for writing, truncate tells whether to empty it. Returns
 * a Windows error code, or NO_ERROR.
 */
DWORD nb_dev_open(const char *name, BOOL write, BOOL truncate, struct nb_dev *dev);

/*
 * Reads at most size bytes into buf. *got gets the number of bytes.
 * Returns FALSE on an error; *got is 0 at the end of the data.
 */
BOOL nb_dev_read(struct nb_dev *dev, void *buf, DWORD size, DWORD *got);

/*
 * Writes size bytes from buf. Returns FALSE on an error.
 */
BOOL nb_dev_write(struct nb_dev *dev, const void *buf, DWORD size);

/*
 * Moves the position to offset bytes from the start. For /dev/zero and
 * /dev/random, and for pipes, the function reads and discards the data
 * if discard is TRUE. Returns FALSE on an error.
 */
BOOL nb_dev_seek(struct nb_dev *dev, ULONGLONG offset, BOOL discard);

/*
 * Returns the size of the file or device in bytes, or 0 if the size is
 * not known.
 */
ULONGLONG nb_dev_size(struct nb_dev *dev);

/*
 * Closes the device.
 */
void nb_dev_close(struct nb_dev *dev);

#endif
