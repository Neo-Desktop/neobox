/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * zones.cpp - The "zones" applet. Puts windows into zones of a layout,
 * as FancyZones of PowerToys does.
 *
 * Usage: zones list
 *        zones show [-m N | -a L,T,R,B] [-g px] LAYOUT
 *        zones move [-m N] [-g px] [-w title] LAYOUT ZONE[-ZONE]
 *        zones run [-g px] LAYOUT
 *        zones -x
 *
 * A layout is "grid:CxR", "cols:N", "cols:P,P,...", "rows:N",
 * "rows:P,P,...", "priority", or the name of a section of zones.ini.
 * A section has the lines "zoneN=L,T,R,B" in percent of the work area.
 *
 * "run" stays in the notification area. Win+Alt+Left and Win+Alt+Right
 * move the active window to the zone before or after its zone.
 * Win+Alt+1 to Win+Alt+9 move it to that zone. On Windows 98, 2000 and
 * later, a window that you drag with the SHIFT key down goes into the
 * zone under the pointer. On Windows 95, the hot keys operate.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbhotkey.h"
#include "../lib/nbmonitor.h"
#include "../lib/nbresident.h"
#include "../lib/nbutil.h"
#include "../lib/nbwinpos.h"

#define ZN_MAX 64           /* The largest number of zones in a layout. */
#define ZN_HK_PREV 1        /* Hot key ID: the zone before. */
#define ZN_HK_NEXT 2        /* Hot key ID: the zone after. */
#define ZN_HK_ZONE 10       /* Hot key IDs 11 to 19: zones 1 to 9. */
#define ZN_TIMER 1          /* The timer of the drag outline. */
#define ZN_EVENT_MOVESIZESTART 0x000A
#define ZN_EVENT_MOVESIZEEND 0x000B

/* A layout: zones in units of 1/10000 of the work area. */
struct zn_layout {
    int n;               /* The number of zones. */
    RECT z[ZN_MAX];      /* The zones, 0 to 10000 on each axis. */
};

/*
 * Reads a list of percents "25,50,25" or a count "3" into weights.
 * Returns the number of parts, or 0 on error.
 */
static int zn_parts(const char *text, int *w, int max)
{
    char *end;
    int n = 0;

    if (strchr(text, ',') == NULL) {
        long count = strtol(text, &end, 10);
        if (*end != '\0' || count < 1 || count > max)
            return 0;
        for (n = 0; n < count; n++)
            w[n] = 1;
        return n;
    }
    while (*text != '\0') {
        long v = strtol(text, &end, 10);
        if (end == text || v <= 0 || n >= max || (*end != ',' && *end != '\0'))
            return 0;
        w[n++] = (int)v;
        text = *end == ',' ? end + 1 : end;
    }
    return n;
}

/*
 * Divides 0 to 10000 into n parts of the weights w. edge gets n + 1
 * positions.
 */
static void zn_edges(const int *w, int n, int *edge)
{
    long sum = 0, run = 0;
    int i;

    for (i = 0; i < n; i++)
        sum += w[i];
    edge[0] = 0;
    for (i = 0; i < n; i++) {
        run += w[i];
        edge[i + 1] = (int)(run * 10000 / sum);
    }
}

/*
 * Reads a custom layout from the section name of zones.ini. Returns
 * FALSE if the section has no zones.
 */
static BOOL zn_custom(const char *name, struct zn_layout *l)
{
    char ini[MAX_PATH], key[16], val[64];
    int i;

    nb_config_path("zones.ini", ini, sizeof ini);
    l->n = 0;
    for (i = 1; i <= ZN_MAX; i++) {
        long v[4];
        int k;
        char *p;
        wsprintfA(key, "zone%d", i);
        if (GetPrivateProfileStringA(name, key, "", val, sizeof val, ini) == 0)
            break;
        p = val;
        for (k = 0; k < 4; k++) {
            v[k] = strtol(p, &p, 10);
            if (v[k] < 0 || v[k] > 100 || (k < 3 && *p++ != ','))
                return FALSE;
        }
        if (v[2] <= v[0] || v[3] <= v[1])
            return FALSE;
        SetRect(&l->z[l->n], (int)v[0] * 100, (int)v[1] * 100, (int)v[2] * 100, (int)v[3] * 100);
        l->n++;
    }
    return l->n > 0;
}

/*
 * Reads a layout text into l. Returns FALSE if the text is not a
 * layout.
 */
static BOOL zn_layout_parse(const char *text, struct zn_layout *l)
{
    int wc[ZN_MAX], wr[ZN_MAX], ec[ZN_MAX + 1], er[ZN_MAX + 1], nc = 1, nr = 1, c, r;

    wc[0] = wr[0] = 1;
    if (strncmp(text, "grid:", 5) == 0) {
        char *x;
        long cols = strtol(text + 5, &x, 10), rows;
        if (*x != 'x')
            return FALSE;
        rows = strtol(x + 1, &x, 10);
        if (*x != '\0' || cols < 1 || rows < 1 || cols * rows > ZN_MAX)
            return FALSE;
        for (nc = 0; nc < cols; nc++)
            wc[nc] = 1;
        for (nr = 0; nr < rows; nr++)
            wr[nr] = 1;
    } else if (strncmp(text, "cols:", 5) == 0) {
        nc = zn_parts(text + 5, wc, ZN_MAX);
    } else if (strncmp(text, "rows:", 5) == 0) {
        nr = zn_parts(text + 5, wr, ZN_MAX);
    } else if (strcmp(text, "priority") == 0) {
        nc = zn_parts("25,50,25", wc, ZN_MAX);
    } else {
        return zn_custom(text, l);
    }
    if (nc == 0 || nr == 0)
        return FALSE;
    zn_edges(wc, nc, ec);
    zn_edges(wr, nr, er);
    l->n = 0;
    for (r = 0; r < nr; r++)
        for (c = 0; c < nc; c++)
            SetRect(&l->z[l->n++], ec[c], er[r], ec[c + 1], er[r + 1]);
    return TRUE;
}

/*
 * Calculates the screen rectangle of zone i of l in the work area,
 * with gap pixels between the zones and at the edges.
 */
static void zn_zone_rect(const struct zn_layout *l, int i, const RECT *work, int gap, RECT *out)
{
    long w = work->right - work->left, h = work->bottom - work->top;
    const RECT *z = &l->z[i];

    out->left = work->left + (LONG)(w * z->left / 10000) + (z->left == 0 ? gap : gap / 2);
    out->top = work->top + (LONG)(h * z->top / 10000) + (z->top == 0 ? gap : gap / 2);
    out->right = work->left + (LONG)(w * z->right / 10000) - (z->right == 10000 ? gap : gap - gap / 2);
    out->bottom = work->top + (LONG)(h * z->bottom / 10000) - (z->bottom == 10000 ? gap : gap - gap / 2);
}

/*
 * Returns the index of the zone of l that holds the point p in the
 * work area, or -1.
 */
static int zn_zone_at(const struct zn_layout *l, const RECT *work, int gap, POINT p)
{
    int i;

    for (i = 0; i < l->n; i++) {
        RECT r;
        zn_zone_rect(l, i, work, gap, &r);
        InflateRect(&r, gap / 2 + 1, gap / 2 + 1);
        if (PtInRect(&r, p))
            return i;
    }
    return -1;
}

/*
 * Returns the index of the zone of l whose rectangle is nearest to
 * the frame r: the zone with the largest overlap.
 */
static int zn_zone_of(const struct zn_layout *l, const RECT *work, int gap, const RECT *frame)
{
    int i, best = -1;
    long best_a = 0;

    for (i = 0; i < l->n; i++) {
        RECT z, x;
        zn_zone_rect(l, i, work, gap, &z);
        if (IntersectRect(&x, &z, frame)) {
            long a = (long)(x.right - x.left) * (x.bottom - x.top);
            if (a > best_a) {
                best_a = a;
                best = i;
            }
        }
    }
    return best;
}

/*
 * Moves the window w into the zones first to last of l on the monitor
 * that has most of the window (mon < 0) or on monitor mon. Returns
 * FALSE on failure.
 */
static BOOL zn_move(HWND w, const struct zn_layout *l, int first, int last, int mon, int gap)
{
    struct nb_monitor m[NB_MAX_MONITORS];
    int n = nb_monitors(m, NB_MAX_MONITORS);
    RECT frame, a, b;

    if (mon < 0) {
        nb_window_frame(w, &frame);
        mon = nb_monitor_of_rect(m, n, &frame);
    }
    zn_zone_rect(l, first, &m[mon].work, gap, &a);
    zn_zone_rect(l, last, &m[mon].work, gap, &b);
    UnionRect(&a, &a, &b);
    return nb_window_move_frame(w, &a);
}

/* The data of a window search by title. */
struct zn_find {
    const char *text; /* The text in the title. */
    HWND found;       /* The first window with the text. */
};

/*
 * Callback of EnumWindows. Finds the first application window with the
 * text in its title. The case of letters is not important.
 */
static BOOL CALLBACK zn_find_proc(HWND w, LPARAM lp)
{
    struct zn_find *f = (struct zn_find *)lp;
    char title[256], low[256], text[256];
    size_t i;

    if (!nb_is_app_window(w))
        return TRUE;
    GetWindowTextA(w, title, sizeof title);
    for (i = 0; title[i] != '\0'; i++)
        low[i] = (char)((title[i] >= 'A' && title[i] <= 'Z') ? title[i] + 32 : title[i]);
    low[i] = '\0';
    for (i = 0; f->text[i] != '\0' && i < sizeof text - 1; i++)
        text[i] = (char)((f->text[i] >= 'A' && f->text[i] <= 'Z') ? f->text[i] + 32 : f->text[i]);
    text[i] = '\0';
    if (strstr(low, text) != NULL) {
        f->found = w;
        return FALSE;
    }
    return TRUE;
}

/*
 * Returns the application window with text in its title, or NULL.
 */
static HWND zn_find_window(const char *text)
{
    struct zn_find f;

    f.text = text;
    f.found = NULL;
    EnumWindows(zn_find_proc, (LPARAM)&f);
    return f.found;
}

/* The resident "zones run" applet. */
class zn_app final : public nb_resident {
public:
    /*
     * Makes the applet with the layout l and the gap.
     */
    zn_app(const struct zn_layout *l, int gap) : nb_resident("zones"), layout(*l), gap(gap) {}

protected:
    /*
     * Registers the hot keys and the drag events.
     */
    BOOL on_start(void) override;

    /*
     * Removes the drag events and the outline.
     */
    void on_stop(void) override;

    /*
     * Moves the active window for a hot key.
     */
    void on_hotkey(int id) override;

    /*
     * Draws the outline of the zone under the pointer during a drag.
     */
    void on_timer(UINT_PTR id) override;

private:
    /*
     * Callback of SetWinEventHook for the start and the end of a move.
     */
    static void CALLBACK win_event(HANDLE hook, DWORD event, HWND w, LONG obj, LONG child,
                                   DWORD thread, DWORD time);

    /*
     * Draws or removes (the same call again) the outline r with XOR.
     */
    static void outline(const RECT *r);

    /*
     * Finds the zone under the pointer. Returns FALSE if there is none.
     */
    BOOL zone_under_pointer(RECT *r);

    struct zn_layout layout; /* The layout. */
    int gap;                 /* The gap in pixels. */
    HANDLE hook = NULL;      /* The win event hook. */
    HWND dragged = NULL;     /* The window that moves now. */
    BOOL drawn = FALSE;      /* The outline is on the screen. */
    RECT drawn_rect = {0, 0, 0, 0}; /* Where the outline is. */
    static zn_app *self;     /* The object for the win event callback. */
};

zn_app *zn_app::self;

/*
 * Registers the hot keys and the drag events.
 */
BOOL zn_app::on_start(void)
{
    typedef HANDLE(WINAPI * set_fn)(DWORD, DWORD, HMODULE, void *, DWORD, DWORD, DWORD);
    set_fn set = (set_fn)(void *)nb_proc("user32.dll", "SetWinEventHook");
    char key[16];
    int i;

    self = this;
    nb_hotkey_register(wnd_, ZN_HK_PREV, "Win+Alt+Left", "zones");
    nb_hotkey_register(wnd_, ZN_HK_NEXT, "Win+Alt+Right", "zones");
    for (i = 1; i <= 9 && i <= layout.n; i++) {
        wsprintfA(key, "Win+Alt+%d", i);
        nb_hotkey_register(wnd_, ZN_HK_ZONE + i, key, "zones");
    }
    if (set != NULL)
        hook = set(ZN_EVENT_MOVESIZESTART, ZN_EVENT_MOVESIZEEND, NULL, (void *)win_event, 0, 0,
                   0 /* WINEVENT_OUTOFCONTEXT */);
    if (hook == NULL)
        fprintf(stderr, "zones: drag to a zone is not available; use the hot keys\n");
    return TRUE;
}

/*
 * Removes the drag events and the outline.
 */
void zn_app::on_stop(void)
{
    typedef BOOL(WINAPI * unhook_fn)(HANDLE);
    unhook_fn unhook = (unhook_fn)(void *)nb_proc("user32.dll", "UnhookWinEvent");

    if (drawn)
        outline(&drawn_rect);
    drawn = FALSE;
    if (hook != NULL && unhook != NULL)
        unhook(hook);
}

/*
 * Moves the active window for a hot key.
 */
void zn_app::on_hotkey(int id)
{
    struct nb_monitor m[NB_MAX_MONITORS];
    int n = nb_monitors(m, NB_MAX_MONITORS), mon, cur;
    HWND w = GetForegroundWindow();
    RECT frame;

    if (w == NULL || !nb_is_app_window(w))
        return;
    nb_window_frame(w, &frame);
    mon = nb_monitor_of_rect(m, n, &frame);
    cur = zn_zone_of(&layout, &m[mon].work, gap, &frame);
    if (id == ZN_HK_PREV)
        cur = cur <= 0 ? layout.n - 1 : cur - 1;
    else if (id == ZN_HK_NEXT)
        cur = (cur < 0 || cur >= layout.n - 1) ? 0 : cur + 1;
    else
        cur = id - ZN_HK_ZONE - 1;
    if (cur >= 0 && cur < layout.n)
        zn_move(w, &layout, cur, cur, mon, gap);
}

/*
 * Draws or removes (the same call again) the outline r with XOR.
 */
void zn_app::outline(const RECT *r)
{
    HDC dc = GetDC(NULL);
    HPEN pen = CreatePen(PS_SOLID, 5, RGB(255, 255, 255));
    HPEN old = (HPEN)SelectObject(dc, pen);
    HBRUSH oldb = (HBRUSH)SelectObject(dc, GetStockObject(NULL_BRUSH));
    int rop = SetROP2(dc, R2_XORPEN);

    Rectangle(dc, r->left, r->top, r->right, r->bottom);
    SetROP2(dc, rop);
    SelectObject(dc, oldb);
    SelectObject(dc, old);
    DeleteObject(pen);
    ReleaseDC(NULL, dc);
}

/*
 * Finds the zone under the pointer. Returns FALSE if there is none.
 */
BOOL zn_app::zone_under_pointer(RECT *r)
{
    struct nb_monitor m[NB_MAX_MONITORS];
    int n = nb_monitors(m, NB_MAX_MONITORS), mon, z;
    POINT p;

    GetCursorPos(&p);
    mon = nb_monitor_at(m, n, p);
    z = zn_zone_at(&layout, &m[mon].work, gap, p);
    if (z < 0)
        return FALSE;
    zn_zone_rect(&layout, z, &m[mon].work, gap, r);
    return TRUE;
}

/*
 * Draws the outline of the zone under the pointer during a drag.
 */
void zn_app::on_timer(UINT_PTR id)
{
    RECT r;
    BOOL show;

    if (id != ZN_TIMER)
        return;
    show = (GetAsyncKeyState(VK_SHIFT) & 0x8000) && zone_under_pointer(&r);
    if (drawn && (!show || !EqualRect(&r, &drawn_rect))) {
        outline(&drawn_rect);
        drawn = FALSE;
    }
    if (show && !drawn) {
        drawn_rect = r;
        outline(&r);
        drawn = TRUE;
    }
}

/*
 * Callback of SetWinEventHook for the start and the end of a move.
 */
void CALLBACK zn_app::win_event(HANDLE hook, DWORD event, HWND w, LONG obj, LONG child,
                                DWORD thread, DWORD time)
{
    RECT r;

    (void)hook;
    (void)obj;
    (void)child;
    (void)thread;
    (void)time;
    if (self == NULL)
        return;
    if (event == ZN_EVENT_MOVESIZESTART) {
        self->dragged = w;
        SetTimer(self->wnd_, ZN_TIMER, 30, NULL);
    } else if (event == ZN_EVENT_MOVESIZEEND && w == self->dragged) {
        KillTimer(self->wnd_, ZN_TIMER);
        if (self->drawn)
            outline(&self->drawn_rect);
        self->drawn = FALSE;
        if ((GetAsyncKeyState(VK_SHIFT) & 0x8000) && self->zone_under_pointer(&r))
            nb_window_move_frame(w, &r);
        self->dragged = NULL;
    }
}

/*
 * Reads "L,T,R,B" into r. Returns FALSE on error.
 */
static BOOL zn_parse_rect(const char *text, RECT *r)
{
    long v[4];
    char *p = (char *)text;
    int k;

    for (k = 0; k < 4; k++) {
        v[k] = strtol(p, &p, 10);
        if (k < 3 && *p++ != ',')
            return FALSE;
    }
    if (*p != '\0' || v[2] <= v[0] || v[3] <= v[1])
        return FALSE;
    SetRect(r, (int)v[0], (int)v[1], (int)v[2], (int)v[3]);
    return TRUE;
}

/*
 * Shows the built-in layouts and the custom layouts of zones.ini.
 */
static int zn_list(void)
{
    char ini[MAX_PATH], names[4096];
    const char *p;
    DWORD n;

    printf("grid:CxR       C columns and R rows\n"
           "cols:N         N columns of the same width\n"
           "cols:P,P,...   Columns with these widths in percent\n"
           "rows:N         N rows of the same height\n"
           "rows:P,P,...   Rows with these heights in percent\n"
           "priority       Three columns: 25, 50 and 25 percent\n");
    nb_config_path("zones.ini", ini, sizeof ini);
    n = GetPrivateProfileSectionNamesA(names, sizeof names, ini);
    for (p = names; n > 0 && *p != '\0'; p += strlen(p) + 1)
        printf("%-14s Custom layout in %s\n", p, ini);
    return 0;
}

/*
 * Writes the usage text and returns 2.
 */
static int zn_usage(void)
{
    fprintf(stderr, "Usage: zones list\n"
                    "       zones show [-m N | -a L,T,R,B] [-g px] LAYOUT\n"
                    "       zones move [-m N] [-g px] [-w title] LAYOUT ZONE[-ZONE]\n"
                    "       zones run [-g px] LAYOUT\n"
                    "       zones -x\n");
    return 2;
}

/*
 * Entry function of the "zones" applet.
 */
int nb_applet_zones(int argc, char **argv)
{
    struct nb_monitor m[NB_MAX_MONITORS];
    struct zn_layout l;
    struct nb_getopt go;
    const char *cmd, *title = NULL;
    unsigned long mon = 0, gap = 8;
    BOOL have_area = FALSE, have_mon = FALSE;
    RECT area;
    int c, n, first, last;

    if (argc == 2 && strcmp(argv[1], "-x") == 0)
        return nb_resident::stop("zones");
    if (argc < 2)
        return zn_usage();
    cmd = argv[1];
    if (strcmp(cmd, "list") == 0)
        return argc == 2 ? zn_list() : zn_usage();
    memset(&go, 0, sizeof go);
    while ((c = nb_getopt(argc - 1, argv + 1, "m:a:g:w:", &go)) != -1) {
        switch (c) {
        case 'm':
            if (!nb_parse_ulong(go.arg, &mon) || mon < 1)
                return zn_usage();
            have_mon = TRUE;
            break;
        case 'a':
            if (!zn_parse_rect(go.arg, &area))
                return zn_usage();
            have_area = TRUE;
            break;
        case 'g':
            if (!nb_parse_ulong(go.arg, &gap) || gap > 200)
                return zn_usage();
            break;
        case 'w': title = go.arg; break;
        default: return zn_usage();
        }
    }
    go.index++;
    if (go.index >= argc)
        return zn_usage();
    if (!zn_layout_parse(argv[go.index], &l)) {
        fprintf(stderr, "zones: \"%s\" is not a layout (\"zones list\" shows them)\n",
                argv[go.index]);
        return 2;
    }
    n = nb_monitors(m, NB_MAX_MONITORS);
    if (have_mon && (int)mon > n) {
        fprintf(stderr, "zones: there is no monitor %lu\n", mon);
        return 1;
    }
    if (!have_area)
        area = m[have_mon ? mon - 1 : 0].work;

    if (strcmp(cmd, "show") == 0) {
        if (go.index + 1 != argc)
            return zn_usage();
        for (c = 0; c < l.n; c++) {
            RECT r;
            zn_zone_rect(&l, c, &area, (int)gap, &r);
            printf("%2d  %ld,%ld,%ld,%ld  %ldx%ld\n", c + 1, (long)r.left, (long)r.top,
                   (long)r.right, (long)r.bottom, (long)(r.right - r.left),
                   (long)(r.bottom - r.top));
        }
        return 0;
    }
    if (strcmp(cmd, "move") == 0) {
        HWND w;
        char *dash;
        if (go.index + 2 != argc)
            return zn_usage();
        first = (int)strtol(argv[go.index + 1], &dash, 10);
        last = *dash == '-' ? (int)strtol(dash + 1, &dash, 10) : first;
        if (*dash != '\0' || first < 1 || last < first || last > l.n) {
            fprintf(stderr, "zones: the layout has the zones 1 to %d\n", l.n);
            return 2;
        }
        w = title != NULL ? zn_find_window(title) : GetForegroundWindow();
        if (w == NULL) {
            fprintf(stderr, "zones: no window was found\n");
            return 1;
        }
        if (!zn_move(w, &l, first - 1, last - 1, have_mon ? (int)mon - 1 : -1, (int)gap)) {
            nb_win_error("zones", "cannot move the window", GetLastError());
            return 1;
        }
        return 0;
    }
    if (strcmp(cmd, "run") == 0) {
        if (go.index + 1 != argc)
            return zn_usage();
        zn_app app(&l, (int)gap);
        return app.run("neobox zones (Win+Alt+Left, Win+Alt+Right, Win+Alt+1 to 9)");
    }
    return zn_usage();
}
