/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * nbmonitor.cpp - The list of monitors and their work areas.
 * EnumDisplayMonitors and GetMonitorInfoA load at run time, because
 * Windows 95 and NT 4.0 do not have them.
 */
#include "nbmonitor.h"

#include <string.h>

#include "nbutil.h"

#ifndef SM_XVIRTUALSCREEN
#define SM_XVIRTUALSCREEN 76
#define SM_YVIRTUALSCREEN 77
#define SM_CXVIRTUALSCREEN 78
#define SM_CYVIRTUALSCREEN 79
#endif

/* The MONITORINFOEXA structure, which old SDKs do not have. */
struct nbm_info {
    DWORD size;    /* The size of the structure. */
    RECT monitor;  /* The monitor rectangle. */
    RECT work;     /* The work area. */
    DWORD flags;   /* 1 for the primary monitor. */
    char name[32]; /* The device name. */
};

typedef BOOL(WINAPI *nbm_enum_fn)(HDC, LPCRECT, BOOL(CALLBACK *)(HMONITOR, HDC, LPRECT, LPARAM),
                                  LPARAM);
typedef BOOL(WINAPI *nbm_info_fn)(HMONITOR, struct nbm_info *);

/* The state of one enumeration. */
struct nbm_walk {
    struct nb_monitor *out; /* The output list. */
    int max;                /* The size of the list. */
    int n;                  /* The number of monitors in the list. */
    nbm_info_fn info;       /* GetMonitorInfoA. */
};

/*
 * Callback of EnumDisplayMonitors. Adds one monitor to the list. The
 * primary monitor goes to index 0.
 */
static BOOL CALLBACK nbm_add(HMONITOR mon, HDC dc, LPRECT rc, LPARAM lp)
{
    struct nbm_walk *w = (struct nbm_walk *)lp;
    struct nbm_info mi;
    struct nb_monitor m;

    (void)dc;
    if (w->n >= w->max)
        return FALSE;
    memset(&mi, 0, sizeof mi);
    mi.size = sizeof mi;
    memset(&m, 0, sizeof m);
    m.handle = (void *)mon;
    m.area = *rc;
    m.work = *rc;
    if (w->info(mon, &mi)) {
        m.area = mi.monitor;
        m.work = mi.work;
        m.primary = (mi.flags & 1) != 0;
        lstrcpynA(m.name, mi.name, sizeof m.name);
    }
    if (m.primary && w->n > 0) {
        w->out[w->n] = w->out[0];
        w->out[0] = m;
    } else {
        w->out[w->n] = m;
    }
    w->n++;
    return TRUE;
}

/*
 * Fills out with up to max monitors, the primary monitor first.
 * Returns the number of monitors. Always returns 1 or more.
 */
int nb_monitors(struct nb_monitor *out, int max)
{
    nbm_enum_fn en = (nbm_enum_fn)(void *)nb_proc("user32.dll", "EnumDisplayMonitors");
    struct nbm_walk w;

    w.out = out;
    w.max = max;
    w.n = 0;
    w.info = (nbm_info_fn)(void *)nb_proc("user32.dll", "GetMonitorInfoA");
    if (en != NULL && w.info != NULL && max > 0)
        en(NULL, NULL, nbm_add, (LPARAM)&w);
    if (w.n > 0)
        return w.n;
    /* Windows 95 and NT 4.0: the primary screen only. */
    memset(out, 0, sizeof *out);
    SetRect(&out->area, 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN));
    if (!SystemParametersInfoA(SPI_GETWORKAREA, 0, &out->work, 0))
        out->work = out->area;
    out->primary = TRUE;
    lstrcpynA(out->name, "DISPLAY", sizeof out->name);
    return 1;
}

/*
 * Returns the distance from p to the rectangle r, as the sum of the
 * horizontal and the vertical distance. Returns 0 if r holds p.
 */
static long nbm_distance(const RECT *r, POINT p)
{
    long dx = p.x < r->left ? r->left - p.x : (p.x >= r->right ? p.x - r->right + 1 : 0);
    long dy = p.y < r->top ? r->top - p.y : (p.y >= r->bottom ? p.y - r->bottom + 1 : 0);

    return dx + dy;
}

/*
 * Returns the index of the monitor in list (n items) that holds the
 * point p. Returns the nearest monitor if no monitor holds p.
 */
int nb_monitor_at(const struct nb_monitor *list, int n, POINT p)
{
    int i, best = 0;
    long best_d = -1;

    for (i = 0; i < n; i++) {
        long d = nbm_distance(&list[i].area, p);
        if (best_d < 0 || d < best_d) {
            best = i;
            best_d = d;
        }
    }
    return best;
}

/*
 * Returns the index of the monitor in list (n items) that has the
 * largest part of the rectangle r.
 */
int nb_monitor_of_rect(const struct nb_monitor *list, int n, const RECT *r)
{
    int i, best = -1;
    long best_area = 0;
    POINT mid;

    for (i = 0; i < n; i++) {
        RECT x;
        if (IntersectRect(&x, &list[i].area, r)) {
            long a = (long)(x.right - x.left) * (x.bottom - x.top);
            if (a > best_area) {
                best = i;
                best_area = a;
            }
        }
    }
    if (best >= 0)
        return best;
    mid.x = (r->left + r->right) / 2;
    mid.y = (r->top + r->bottom) / 2;
    return nb_monitor_at(list, n, mid);
}

/*
 * Gets the rectangle that holds all monitors. On Windows 95 and NT
 * 4.0, this is the primary screen.
 */
void nb_virtual_screen(RECT *r)
{
    int w = GetSystemMetrics(SM_CXVIRTUALSCREEN), h = GetSystemMetrics(SM_CYVIRTUALSCREEN);

    if (w <= 0 || h <= 0) {
        SetRect(r, 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN));
        return;
    }
    r->left = GetSystemMetrics(SM_XVIRTUALSCREEN);
    r->top = GetSystemMetrics(SM_YVIRTUALSCREEN);
    r->right = r->left + w;
    r->bottom = r->top + h;
}
