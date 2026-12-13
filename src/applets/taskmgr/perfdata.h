/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * perfdata.h - Disk and network counters for the Performance page of
 * the taskmgr applet.
 */
#ifndef NEOBOX_TASKMGR_PERFDATA_H
#define NEOBOX_TASKMGR_PERFDATA_H

#include <windows.h>

#define TM_HISTORY 60 /* Seconds of graph history. */
#define TM_MAXRES 6   /* Most disk and network resources. */

/* The type of a resource. */
enum tm_res_kind {
    TM_RES_DISK,
    TM_RES_NET
};

/*
 * One disk or network adapter of the Performance page.
 *
 * Disk:    active = active time (%), rate1 = read, rate2 = write
 *          (bytes per second), capacity = size in bytes.
 * Network: rate1 = receive, rate2 = send (bits per second),
 *          capacity = link speed in bits per second.
 */
struct tm_res {
    enum tm_res_kind kind;
    char title[64];            /* For example "Disk 0 (C: D:)" or "Ethernet". */
    char detail[160];          /* Disk model or adapter description. */
    BOOL has_active;           /* TRUE if the active time is known. */
    double active;
    double rate1, rate2;
    double hist[TM_HISTORY];   /* Active time. */
    double hist1[TM_HISTORY];  /* rate1. */
    double hist2[TM_HISTORY];  /* rate2. */
    ULONGLONG capacity;

    /* Private state. */
    DWORD id;                  /* Disk number or interface index. */
    BOOL dyn;                  /* TRUE for the Windows 9x disk statistics. */
    BOOL primed;               /* TRUE after the first sample. */
    DWORD prev_tick;
    ULONGLONG prev1, prev2, prev_idle, prev_query, prev_busy;
};

/*
 * Finds the physical disks and the connected network adapters. Fills
 * at most max entries of res. Returns the number of entries.
 */
int tm_res_init(struct tm_res *res, int max);

/*
 * Reads the counters of each resource and adds one sample to the
 * histories.
 */
void tm_res_update(struct tm_res *res, int count);

/*
 * Returns a round scale maximum (1, 2 or 5 times a power of ten) that
 * is not less than any value of the histories a and b. b can be NULL.
 * The result is not less than floor.
 */
double tm_res_scale(const double *a, const double *b, double floor);

#endif
