/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * nbmonitor.h - The list of monitors and their work areas. Windows 98
 * and 2000 and later can have more than one monitor. On Windows 95 and
 * NT 4.0, the list has the primary screen only.
 */
#ifndef NB_MONITOR_H
#define NB_MONITOR_H

#include <windows.h>

#define NB_MAX_MONITORS 16

/* One monitor. */
struct nb_monitor {
    RECT area;     /* The monitor rectangle in virtual screen pixels. */
    RECT work;     /* The work area: the area without the taskbar. */
    BOOL primary;  /* TRUE for the primary monitor. */
    char name[32]; /* The device name, for example "\\.\DISPLAY1". */
    void *handle;  /* The HMONITOR, or NULL on Windows 95 and NT 4.0. */
};

/*
 * Fills out with up to max monitors, the primary monitor first.
 * Returns the number of monitors. Always returns 1 or more.
 */
int nb_monitors(struct nb_monitor *out, int max);

/*
 * Returns the index of the monitor in list (n items) that holds the
 * point p. Returns the nearest monitor if no monitor holds p.
 */
int nb_monitor_at(const struct nb_monitor *list, int n, POINT p);

/*
 * Returns the index of the monitor in list (n items) that has the
 * largest part of the rectangle r.
 */
int nb_monitor_of_rect(const struct nb_monitor *list, int n, const RECT *r);

/*
 * Gets the rectangle that holds all monitors. On Windows 95 and NT
 * 4.0, this is the primary screen.
 */
void nb_virtual_screen(RECT *r);

#endif
