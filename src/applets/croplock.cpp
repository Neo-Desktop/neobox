/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * croplock.cpp - The "croplock" applet. Shows one part of a window in a
 * small window of its own, as Crop And Lock of PowerToys does.
 *
 * Usage: croplock [-t] [-w title -r X,Y,W,H]
 *
 * Without -w, the applet shows a cross pointer: drag a rectangle over
 * a window. The window under the start of the drag is the source.
 * With -w and -r, the source is the first window with the title text,
 * and the part is the rectangle X,Y,W,H in its client area.
 *
 * Reparent mode (the default, all Windows versions) moves the source
 * window into the new window, so that you can use the part. Closing
 * the new window puts the source window back.
 * Thumbnail mode (-t, Vista and later) shows a live DWM picture of the
 * part. The source window stays where it is.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbscreen.h"
#include "../lib/nbutil.h"
#include "../lib/nbwinpos.h"

#define CL_CLASS "neobox.croplock"

/* DWM_THUMBNAIL_PROPERTIES, which old SDKs do not have. */
struct cl_thumb_props {
    DWORD flags;        /* DWM_TNP_* flags. */
    RECT dest;          /* The destination rectangle. */
    RECT source;        /* The source rectangle. */
    BYTE opacity;       /* The opacity. */
    BOOL visible;       /* TRUE to show the thumbnail. */
    BOOL client_only;   /* TRUE for the client area only. */
};

typedef HRESULT(WINAPI *cl_reg_fn)(HWND, HWND, void **);
typedef HRESULT(WINAPI *cl_upd_fn)(void *, const struct cl_thumb_props *);
typedef HRESULT(WINAPI *cl_unreg_fn)(void *);

/* The state of the applet. */
static struct {
    HWND source;          /* The source window. */
    HWND frame;           /* The new window. */
    HWND old_parent;      /* The parent of the source before reparent mode. */
    WINDOWPLACEMENT place; /* The placement of the source before reparent mode. */
    LONG old_style;       /* The style of the source before reparent mode. */
    RECT part;            /* The part in client coordinates of the source. */
    BOOL thumb_mode;      /* TRUE for thumbnail mode. */
    void *thumb;          /* The DWM thumbnail. */
    POINT drag_from;      /* The start of the drag on the overlay. */
    BOOL dragging;        /* A drag runs on the overlay. */
    BOOL drawn;           /* The drag rectangle is on the screen. */
    RECT drawn_rect;      /* Where the drag rectangle is. */
    BOOL picked;          /* The user finished the drag. */
} cl;

/*
 * Draws or removes (the same call again) the rectangle r with XOR on
 * the screen.
 */
static void cl_xor_rect(const RECT *r)
{
    HDC dc = GetDC(NULL);
    HPEN pen = CreatePen(PS_DOT, 1, RGB(255, 255, 255));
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
 * Makes the normalized rectangle between two points.
 */
static void cl_rect(POINT a, POINT b, RECT *r)
{
    r->left = a.x < b.x ? a.x : b.x;
    r->top = a.y < b.y ? a.y : b.y;
    r->right = a.x < b.x ? b.x : a.x;
    r->bottom = a.y < b.y ? b.y : a.y;
}

/*
 * Window procedure of the selection overlay. A drag selects the part.
 */
static LRESULT CALLBACK cl_pick_proc(HWND wnd, UINT msg, WPARAM wp, LPARAM lp)
{
    POINT p;
    RECT r;

    switch (msg) {
    case WM_LBUTTONDOWN:
        GetCursorPos(&cl.drag_from);
        cl.dragging = TRUE;
        SetCapture(wnd);
        return 0;
    case WM_MOUSEMOVE:
        if (cl.dragging) {
            GetCursorPos(&p);
            cl_rect(cl.drag_from, p, &r);
            if (cl.drawn)
                cl_xor_rect(&cl.drawn_rect);
            cl_xor_rect(&r);
            cl.drawn_rect = r;
            cl.drawn = TRUE;
        }
        return 0;
    case WM_LBUTTONUP:
        if (cl.drawn)
            cl_xor_rect(&cl.drawn_rect);
        ReleaseCapture();
        GetCursorPos(&p);
        cl_rect(cl.drag_from, p, &r);
        cl.dragging = FALSE;
        cl.drawn = FALSE;
        /* The overlay hides first, so that WindowFromPoint finds the source. */
        ShowWindow(wnd, SW_HIDE);
        cl.source = nb_window_at(cl.drag_from);
        if (cl.source != NULL && r.right - r.left > 4 && r.bottom - r.top > 4) {
            POINT o = {0, 0};
            ClientToScreen(cl.source, &o);
            OffsetRect(&r, -o.x, -o.y);
            cl.part = r;
            cl.picked = TRUE;
        }
        DestroyWindow(wnd);
        return 0;
    case WM_KEYDOWN:
        if (wp == VK_ESCAPE)
            DestroyWindow(wnd);
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    default:
        return DefWindowProcA(wnd, msg, wp, lp);
    }
}

/*
 * Puts the source window back in its place after reparent mode.
 */
static void cl_restore(void)
{
    if (cl.thumb_mode || cl.source == NULL || !IsWindow(cl.source))
        return;
    SetParent(cl.source, cl.old_parent);
    SetWindowLongA(cl.source, GWL_STYLE, cl.old_style);
    cl.place.length = sizeof cl.place;
    SetWindowPlacement(cl.source, &cl.place);
    SetWindowPos(cl.source, NULL, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
}

/*
 * Window procedure of the new window that shows the part.
 */
static LRESULT CALLBACK cl_frame_proc(HWND wnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_CLOSE:
        cl_restore();
        DestroyWindow(wnd);
        return 0;
    case WM_DESTROY:
        if (cl.thumb != NULL) {
            cl_unreg_fn unreg = (cl_unreg_fn)(void *)nb_proc("dwmapi.dll", "DwmUnregisterThumbnail");
            if (unreg != NULL)
                unreg(cl.thumb);
            cl.thumb = NULL;
        }
        PostQuitMessage(0);
        return 0;
    default:
        return DefWindowProcA(wnd, msg, wp, lp);
    }
}

/*
 * Makes the new window with a client area of the size of the part.
 * Returns FALSE on failure.
 */
static BOOL cl_make_frame(void)
{
    WNDCLASSA wc;
    RECT r = cl.part;
    char title[160], st[120];
    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN;
    POINT o = {0, 0};

    memset(&wc, 0, sizeof wc);
    wc.lpfnWndProc = cl_frame_proc;
    wc.hInstance = GetModuleHandleA(NULL);
    wc.hCursor = LoadCursorA(NULL, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    wc.lpszClassName = CL_CLASS;
    RegisterClassA(&wc);
    GetWindowTextA(cl.source, st, sizeof st);
    _snprintf(title, sizeof title, "Crop of %s", st);
    title[sizeof title - 1] = '\0';
    /* Put the new window over the part. */
    ClientToScreen(cl.source, &o);
    OffsetRect(&r, o.x, o.y);
    AdjustWindowRectEx(&r, style, FALSE, WS_EX_TOPMOST);
    cl.frame = CreateWindowExA(WS_EX_TOPMOST, CL_CLASS, title, style, r.left, r.top,
                               r.right - r.left, r.bottom - r.top, NULL, NULL, wc.hInstance, NULL);
    return cl.frame != NULL;
}

/*
 * Starts thumbnail mode: a DWM thumbnail of the part. Returns FALSE if
 * DWM is not available.
 */
static BOOL cl_thumbnail(void)
{
    cl_reg_fn reg = (cl_reg_fn)(void *)nb_proc("dwmapi.dll", "DwmRegisterThumbnail");
    cl_upd_fn upd = (cl_upd_fn)(void *)nb_proc("dwmapi.dll", "DwmUpdateThumbnailProperties");
    struct cl_thumb_props tp;

    if (reg == NULL || upd == NULL) {
        fprintf(stderr, "croplock: thumbnail mode needs Windows Vista or later\n");
        return FALSE;
    }
    if (reg(cl.frame, cl.source, &cl.thumb) != S_OK) {
        fprintf(stderr, "croplock: cannot make the thumbnail\n");
        return FALSE;
    }
    memset(&tp, 0, sizeof tp);
    tp.flags = 0x1 | 0x2 | 0x8 | 0x10; /* RECTDESTINATION, RECTSOURCE, VISIBLE, SOURCECLIENTAREAONLY */
    SetRect(&tp.dest, 0, 0, cl.part.right - cl.part.left, cl.part.bottom - cl.part.top);
    tp.source = cl.part;
    tp.visible = TRUE;
    tp.client_only = TRUE;
    upd(cl.thumb, &tp);
    return TRUE;
}

/*
 * Starts reparent mode: the source window moves into the new window,
 * so that the part is at the top left of the client area.
 */
static BOOL cl_reparent(void)
{
    LONG style;

    cl.place.length = sizeof cl.place;
    GetWindowPlacement(cl.source, &cl.place);
    cl.old_parent = GetParent(cl.source);
    cl.old_style = GetWindowLongA(cl.source, GWL_STYLE);
    if (IsZoomed(cl.source) || IsIconic(cl.source))
        ShowWindow(cl.source, SW_RESTORE);
    /* A child window without a frame: its window and client origins are the same. */
    style = (cl.old_style & ~(WS_POPUP | WS_CAPTION | WS_THICKFRAME | WS_BORDER | WS_DLGFRAME)) |
            WS_CHILD;
    SetLastError(0);
    if (SetParent(cl.source, cl.frame) == NULL && GetLastError() != 0) {
        nb_win_error("croplock", "cannot move the window", GetLastError());
        return FALSE;
    }
    SetWindowLongA(cl.source, GWL_STYLE, style);
    SetWindowPos(cl.source, NULL, -cl.part.left, -cl.part.top, 0, 0,
                 SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
    return TRUE;
}

/*
 * Lets the user select the part on an overlay. Returns FALSE on ESC.
 */
static BOOL cl_pick(void)
{
    HWND ov;

    fprintf(stderr, "Drag a rectangle over a window. Push ESC to stop.\n");
    ov = nb_overlay_window(CL_CLASS ".pick", cl_pick_proc);
    if (ov == NULL) {
        fprintf(stderr, "croplock: cannot open the window\n");
        return FALSE;
    }
    /* The overlay is not visible: the drag shows the screen under it. */
    SetWindowLongA(ov, GWL_EXSTYLE, GetWindowLongA(ov, GWL_EXSTYLE) | WS_EX_TRANSPARENT);
    nb_message_loop();
    return cl.picked;
}

/* The data of a window search by title. */
struct cl_find {
    const char *text; /* The text in the title. */
    HWND found;       /* The first window with the text. */
};

/*
 * Callback of EnumWindows. Finds the first application window with
 * the text in its title.
 */
static BOOL CALLBACK cl_find_proc(HWND w, LPARAM lp)
{
    struct cl_find *f = (struct cl_find *)lp;
    char title[256];

    if (!nb_is_app_window(w))
        return TRUE;
    GetWindowTextA(w, title, sizeof title);
    if (strstr(title, f->text) != NULL) {
        f->found = w;
        return FALSE;
    }
    return TRUE;
}

/*
 * Writes the usage text and returns 2.
 */
static int cl_usage(void)
{
    fprintf(stderr, "Usage: croplock [-t] [-w title -r X,Y,W,H]\n"
                    "  -t  Thumbnail mode (Vista and later).\n"
                    "  -w  The source window: the first window with this text in its title.\n"
                    "  -r  The part in the client area of the source window.\n");
    return 2;
}

/*
 * Entry function of the "croplock" applet.
 */
int nb_applet_croplock(int argc, char **argv)
{
    struct nb_getopt go;
    const char *title = NULL, *rect = NULL;
    int c;

    memset(&go, 0, sizeof go);
    memset(&cl, 0, sizeof cl);
    while ((c = nb_getopt(argc, argv, "tw:r:", &go)) != -1) {
        switch (c) {
        case 't': cl.thumb_mode = TRUE; break;
        case 'w': title = go.arg; break;
        case 'r': rect = go.arg; break;
        default: return cl_usage();
        }
    }
    if (go.index < argc || (title == NULL) != (rect == NULL))
        return cl_usage();
    if (title != NULL) {
        struct cl_find f;
        long v[4];
        char *p = (char *)rect;
        for (c = 0; c < 4; c++) {
            v[c] = strtol(p, &p, 10);
            if (c < 3 && *p++ != ',')
                return cl_usage();
        }
        if (*p != '\0' || v[2] <= 0 || v[3] <= 0)
            return cl_usage();
        f.text = title;
        f.found = NULL;
        EnumWindows(cl_find_proc, (LPARAM)&f);
        if (f.found == NULL) {
            fprintf(stderr, "croplock: no window has \"%s\" in its title\n", title);
            return 1;
        }
        cl.source = f.found;
        SetRect(&cl.part, (int)v[0], (int)v[1], (int)(v[0] + v[2]), (int)(v[1] + v[3]));
    } else if (!cl_pick()) {
        return 1;
    }
    if (!cl_make_frame()) {
        fprintf(stderr, "croplock: cannot open the window\n");
        return 1;
    }
    if (!(cl.thumb_mode ? cl_thumbnail() : cl_reparent())) {
        DestroyWindow(cl.frame);
        return 1;
    }
    ShowWindow(cl.frame, SW_SHOW);
    nb_message_loop();
    return 0;
}
