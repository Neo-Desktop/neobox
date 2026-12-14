/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * nblnk.h - A reader for shortcut (.lnk) files in the Shell Link
 * format.
 *
 * The reader does not use the shell, thus it also operates on
 * Windows 95 without Internet Explorer.
 */
#ifndef NEOBOX_NBLNK_H
#define NEOBOX_NBLNK_H

#include <windows.h>

/* The data of one shortcut (.lnk) file. */
struct nb_lnk {
    char target[MAX_PATH * 2];
    char args[1024];
    char workdir[MAX_PATH];
    char desc[512];
    char icon[MAX_PATH];
    char relpath[MAX_PATH];
    int icon_index;
    WORD hotkey;
    DWORD show;
    DWORD size;
    FILETIME write;
};

/*
 * Reads the shortcut data from the file bytes data (len bytes) into
 * *k. Returns FALSE if the data is not a shortcut.
 */
BOOL nb_lnk_parse(const BYTE *data, DWORD len, struct nb_lnk *k);

/*
 * Reads the shortcut file path into *k. Returns FALSE if the applet
 * cannot read the file, or if the file is not a shortcut.
 */
BOOL nb_lnk_read_file(const char *path, struct nb_lnk *k);

#endif /* NEOBOX_NBLNK_H */
