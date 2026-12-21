/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * nbwinpos.cpp - Top-level windows: find, record, set and move them.
 */
#include "nbwinpos.h"

#include <string.h>

#include "nbproc.h"
#include "nbutil.h"

#define NBW_DWMWA_EXTENDED_FRAME_BOUNDS 9
#define NBW_DWMWA_CLOAKED 14

typedef HRESULT(WINAPI *nbw_dwm_fn)(HWND, DWORD, void *, DWORD);

/*
 * Returns DwmGetWindowAttribute, or NULL before Vista.
 */
static nbw_dwm_fn nbw_dwm(void)
{
    static nbw_dwm_fn fn;
    static BOOL looked;

    if (!looked) {
        fn = (nbw_dwm_fn)(void *)nb_proc("dwmapi.dll", "DwmGetWindowAttribute");
        looked = TRUE;
    }
    return fn;
}

/*
 * Returns TRUE if wnd is an application window: visible, not owned,
 * not a tool window, with a title, and not hidden by DWM (cloaked).
 */
BOOL nb_is_app_window(HWND wnd)
{
    nbw_dwm_fn dwm = nbw_dwm();
    LONG ex;

    if (!IsWindowVisible(wnd) || GetWindow(wnd, GW_OWNER) != NULL)
        return FALSE;
    ex = GetWindowLongA(wnd, GWL_EXSTYLE);
    if ((ex & WS_EX_TOOLWINDOW) != 0 || GetWindowTextLengthA(wnd) == 0)
        return FALSE;
    if (dwm != NULL) {
        DWORD cloaked = 0;
        if (dwm(wnd, NBW_DWMWA_CLOAKED, &cloaked, sizeof cloaked) == S_OK && cloaked != 0)
            return FALSE;
    }
    return TRUE;
}

/* The state of one nb_app_windows walk. */
struct nbw_list {
    HWND *out; /* The output list. */
    int max;   /* The size of the list. */
    int n;     /* The number of windows in the list. */
};

/*
 * Callback of EnumWindows. Adds an application window to the list.
 */
static BOOL CALLBACK nbw_add(HWND wnd, LPARAM lp)
{
    struct nbw_list *l = (struct nbw_list *)lp;

    if (nb_is_app_window(wnd)) {
        if (l->n >= l->max)
            return FALSE;
        l->out[l->n++] = wnd;
    }
    return TRUE;
}

/*
 * Fills out with up to max application windows, from the top of the
 * Z order. Returns the number of windows.
 */
int nb_app_windows(HWND *out, int max)
{
    struct nbw_list l;

    l.out = out;
    l.max = max;
    l.n = 0;
    EnumWindows(nbw_add, (LPARAM)&l);
    return l.n;
}

/*
 * Gets the visible frame of wnd in screen pixels. Without DWM, this is
 * the window rectangle.
 */
void nb_window_frame(HWND wnd, RECT *r)
{
    nbw_dwm_fn dwm = nbw_dwm();

    if (dwm != NULL && dwm(wnd, NBW_DWMWA_EXTENDED_FRAME_BOUNDS, r, sizeof *r) == S_OK)
        return;
    GetWindowRect(wnd, r);
}

/*
 * Records the position, program, title and class of wnd. Returns
 * FALSE if wnd is not a window.
 */
BOOL nb_winpos_get(HWND wnd, struct nb_winpos *p)
{
    memset(p, 0, sizeof *p);
    if (!IsWindow(wnd))
        return FALSE;
    p->wnd = wnd;
    p->place.length = sizeof p->place;
    if (!GetWindowPlacement(wnd, &p->place))
        return FALSE;
    nb_window_frame(wnd, &p->frame);
    GetWindowThreadProcessId(wnd, &p->pid);
    nb_proc_image_path(p->pid, p->exe, sizeof p->exe);
    GetWindowTextA(wnd, p->title, sizeof p->title);
    GetClassNameA(wnd, p->cls, sizeof p->cls);
    return TRUE;
}

/*
 * Gives the window wnd the placement of p (the normal rectangle and
 * the show state). Returns FALSE on failure.
 */
BOOL nb_winpos_apply(HWND wnd, const struct nb_winpos *p)
{
    WINDOWPLACEMENT wp = p->place;

    wp.length = sizeof wp;
    wp.flags = 0;
    /* Do not start a window minimized if it was minimized: show it normal. */
    if (wp.showCmd == SW_SHOWMINIMIZED || wp.showCmd == SW_MINIMIZE)
        wp.showCmd = SW_SHOWMINNOACTIVE;
    return SetWindowPlacement(wnd, &wp);
}

/*
 * Moves and sizes wnd so that its visible frame is r. Restores a
 * maximized or minimized window first. Returns FALSE on failure.
 */
BOOL nb_window_move_frame(HWND wnd, const RECT *r)
{
    RECT outer, frame;

    if (IsZoomed(wnd) || IsIconic(wnd))
        ShowWindow(wnd, SW_RESTORE);
    GetWindowRect(wnd, &outer);
    nb_window_frame(wnd, &frame);
    /* The invisible borders are the difference between the two rectangles. */
    return SetWindowPos(wnd, NULL, r->left - (frame.left - outer.left),
                        r->top - (frame.top - outer.top),
                        (r->right - r->left) + (frame.left - outer.left) + (outer.right - frame.right),
                        (r->bottom - r->top) + (frame.top - outer.top) + (outer.bottom - frame.bottom),
                        SWP_NOZORDER | SWP_NOACTIVATE);
}

/*
 * Returns the top-level window at the screen point p, or NULL.
 */
HWND nb_window_at(POINT p)
{
    HWND w = WindowFromPoint(p), parent;

    while (w != NULL && (GetWindowLongA(w, GWL_STYLE) & WS_CHILD) != 0 &&
           (parent = GetParent(w)) != NULL)
        w = parent;
    return w;
}
