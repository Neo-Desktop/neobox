/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * nbwinpos.h - Top-level windows: find the application windows, record
 * and set their positions, and move a window by its visible frame.
 * All functions operate on Windows 95. On Vista and later, the visible
 * frame comes from DWM, because Windows 10 adds invisible borders.
 */
#ifndef NB_WINPOS_H
#define NB_WINPOS_H

#include <windows.h>

/* The recorded position of one window. */
struct nb_winpos {
    HWND wnd;              /* The window. */
    WINDOWPLACEMENT place; /* The placement: normal rectangle and show state. */
    RECT frame;            /* The visible frame in screen pixels. */
    DWORD pid;             /* The process ID. */
    char exe[MAX_PATH];    /* The program path, or "" if not known. */
    char title[128];       /* The window title. */
    char cls[64];          /* The window class. */
};

/*
 * Returns TRUE if wnd is an application window: visible, not owned,
 * not a tool window, with a title, and not hidden by DWM (cloaked).
 */
BOOL nb_is_app_window(HWND wnd);

/*
 * Fills out with up to max application windows, from the top of the
 * Z order. Returns the number of windows.
 */
int nb_app_windows(HWND *out, int max);

/*
 * Records the position, program, title and class of wnd. Returns
 * FALSE if wnd is not a window.
 */
BOOL nb_winpos_get(HWND wnd, struct nb_winpos *p);

/*
 * Gives the window wnd the placement of p (the normal rectangle and
 * the show state). Returns FALSE on failure.
 */
BOOL nb_winpos_apply(HWND wnd, const struct nb_winpos *p);

/*
 * Gets the visible frame of wnd in screen pixels. Without DWM, this is
 * the window rectangle.
 */
void nb_window_frame(HWND wnd, RECT *r);

/*
 * Moves and sizes wnd so that its visible frame is r. Restores a
 * maximized or minimized window first. Returns FALSE on failure.
 */
BOOL nb_window_move_frame(HWND wnd, const RECT *r);

/*
 * Returns the top-level window at the screen point p, or NULL.
 */
HWND nb_window_at(POINT p);

#endif
