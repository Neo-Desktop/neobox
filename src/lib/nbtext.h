/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * nbtext.h - A text file as a list of lines, for applets that edit
 * configuration files (hosts, AUTOEXEC.BAT). The save makes a backup
 * copy first.
 */
#ifndef NB_TEXT_H
#define NB_TEXT_H

#include <windows.h>

/* The lines of a text file, without the line ends. */
struct nb_lines {
    char **line;  /* The lines. Each is a separate nb_alloc block. */
    int count;    /* Number of lines. */
    int cap;      /* Capacity of line. */
};

/*
 * Reads a text file into l. A missing file gives an empty list.
 * Returns NO_ERROR or a Windows error code.
 */
DWORD nb_lines_load(const char *path, struct nb_lines *l);

/*
 * If the file exists and backup_suffix is not NULL, copies path to
 * path + backup_suffix. Then writes l to path with CR LF line ends.
 * Returns NO_ERROR or a Windows error code.
 */
DWORD nb_lines_save(const char *path, const struct nb_lines *l, const char *backup_suffix);

/*
 * Inserts a copy of text as line index (count appends). Returns FALSE
 * if there is not sufficient memory.
 */
BOOL nb_lines_insert(struct nb_lines *l, int index, const char *text);

/*
 * Replaces line index with a copy of text. Returns FALSE if there is
 * not sufficient memory; the line then stays.
 */
BOOL nb_lines_set(struct nb_lines *l, int index, const char *text);

/*
 * Removes line index.
 */
void nb_lines_remove(struct nb_lines *l, int index);

/*
 * Releases all lines.
 */
void nb_lines_free(struct nb_lines *l);

#endif
