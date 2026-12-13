/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * apphist.h - The data of the App history page of the taskmgr applet:
 * the CPU time and the disk I/O of each program since the task manager
 * started.
 */
#ifndef NEOBOX_TASKMGR_APPHIST_H
#define NEOBOX_TASKMGR_APPHIST_H

#include <windows.h>

#include "../../lib/nbproc.h"

/* The usage of one program (all its processes together). */
struct tm_app_usage {
    char name[MAX_PATH];  /* Image name, for example "notepad.exe". */
    ULONGLONG cpu;        /* CPU time in 100 ns units. */
    ULONGLONG read;       /* Bytes read (all I/O). */
    ULONGLONG write;      /* Bytes written (all I/O). */
    DWORD running;        /* Processes of the program that run now. */
};

/*
 * Adds the change since the last call for each process of the snapshot.
 * Processes that stopped keep their totals. At the first call, the
 * function records the start values, so the totals count only the use
 * after that call.
 */
void tm_hist_update(const struct nb_proclist *pl);

/*
 * Returns the number of programs, and sets *list to the usage of each.
 * The list stays valid until the next call of tm_hist_update.
 */
int tm_hist_list(const struct tm_app_usage **list);

/*
 * Returns the local time of the first call of tm_hist_update.
 */
const SYSTEMTIME *tm_hist_since(void);

#endif
