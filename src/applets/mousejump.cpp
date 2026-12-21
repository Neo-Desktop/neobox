/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * mousejump.cpp - The "mousejump" applet. Moves the pointer far with
 * one click on a small picture of all screens, as Mouse Jump of
 * PowerToys does.
 *
 * Usage: mousejump                 Show the picture now.
 *        mousejump -r [-k hotkey]  Stay in the notification area. The
 *                                  hot key (Win+Shift+J) shows it.
 *        mousejump -x              Stop the running copy.
 *        mousejump -p X,Y W,H SW,SH
 *                                  Show where a click at X,Y on a
 *                                  picture of W,H goes on screens of
 *                                  SW,SH (a test).
 *
 * A click on the picture moves the pointer to that point of the
 * screens. ESC or a click outside closes the picture.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbhotkey.h"
#include "../lib/nbmonitor.h"
#include "../lib/nbresident.h"
#include "../lib/nbscreen.h"
#include "../lib/nbutil.h"

#define MJ_CLASS "neobox.mousejump.picture"
#define MJ_HOTKEY 1

/* The state of the open picture. */
static struct {
    struct nb_memdc shot; /* The picture of all screens. */
    RECT screens;         /* The virtual screen. */
    BOOL resident;        /* The picture closes without the end of the loop. */
} mj;

/*
 * Converts the point p on a picture of w by h pixels into a point of
 * the virtual screen vs.
 */
static POINT mj_map(POINT p, int w, int h, const RECT *vs)
{
    POINT out;

    /* MulDiv rounds; a click on the last pixel row stays inside. */
    out.x = vs->left + MulDiv(p.x, vs->right - vs->left, w > 0 ? w : 1);
    out.y = vs->top + MulDiv(p.y, vs->bottom - vs->top, h > 0 ? h : 1);
    if (out.x >= vs->right)
        out.x = vs->right - 1;
    if (out.y >= vs->bottom)
        out.y = vs->bottom - 1;
    return out;
}

/*
 * Window procedure of the picture.
 */
static LRESULT CALLBACK mj_proc(HWND wnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(wnd, &ps);
        RECT r;
        GetClientRect(wnd, &r);
        /* HALFTONE gives a better picture on NT; Windows 9x uses COLORONCOLOR. */
        SetStretchBltMode(dc, nb_nt_at_least(4, 0) ? HALFTONE : COLORONCOLOR);
        SetBrushOrgEx(dc, 0, 0, NULL);
        StretchBlt(dc, 0, 0, r.right, r.bottom, mj.shot.dc, 0, 0, mj.shot.w, mj.shot.h, SRCCOPY);
        EndPaint(wnd, &ps);
        return 0;
    }
    case WM_LBUTTONUP: {
        RECT r;
        POINT p;
        GetClientRect(wnd, &r);
        p.x = (short)LOWORD(lp);
        p.y = (short)HIWORD(lp);
        p = mj_map(p, r.right, r.bottom, &mj.screens);
        DestroyWindow(wnd);
        SetCursorPos(p.x, p.y);
        return 0;
    }
    case WM_KEYDOWN:
        if (wp == VK_ESCAPE)
            DestroyWindow(wnd);
        return 0;
    case WM_ACTIVATE:
        if (LOWORD(wp) == WA_INACTIVE)
            DestroyWindow(wnd);
        return 0;
    case WM_DESTROY:
        nb_memdc_free(&mj.shot);
        if (!mj.resident)
            PostQuitMessage(0);
        return 0;
    default:
        return DefWindowProcA(wnd, msg, wp, lp);
    }
}

/*
 * Takes the picture of all screens and opens the window at the
 * pointer. Returns FALSE on failure.
 */
static BOOL mj_open(void)
{
    struct nb_monitor m[NB_MAX_MONITORS];
    int n = nb_monitors(m, NB_MAX_MONITORS), mon, vw, vh, w, h, x, y;
    WNDCLASSA wc;
    HDC screen;
    HWND wnd;
    POINT p;

    if (FindWindowA(MJ_CLASS, NULL) != NULL)
        return TRUE;
    nb_virtual_screen(&mj.screens);
    vw = mj.screens.right - mj.screens.left;
    vh = mj.screens.bottom - mj.screens.top;
    if (!nb_memdc_make(&mj.shot, vw, vh))
        return FALSE;
    screen = GetDC(NULL);
    BitBlt(mj.shot.dc, 0, 0, vw, vh, screen, mj.screens.left, mj.screens.top, SRCCOPY);
    ReleaseDC(NULL, screen);
    /* The picture is half the width of the monitor of the pointer. */
    GetCursorPos(&p);
    mon = nb_monitor_at(m, n, p);
    w = (m[mon].work.right - m[mon].work.left) / 2;
    h = MulDiv(w, vh, vw);
    if (h > (m[mon].work.bottom - m[mon].work.top) * 2 / 3) {
        h = (m[mon].work.bottom - m[mon].work.top) * 2 / 3;
        w = MulDiv(h, vw, vh);
    }
    x = p.x - w / 2;
    y = p.y - h / 2;
    if (x < m[mon].work.left)
        x = m[mon].work.left;
    if (y < m[mon].work.top)
        y = m[mon].work.top;
    if (x + w > m[mon].work.right)
        x = m[mon].work.right - w;
    if (y + h > m[mon].work.bottom)
        y = m[mon].work.bottom - h;
    memset(&wc, 0, sizeof wc);
    wc.lpfnWndProc = mj_proc;
    wc.hInstance = GetModuleHandleA(NULL);
    wc.hCursor = LoadCursorA(NULL, IDC_CROSS);
    wc.lpszClassName = MJ_CLASS;
    RegisterClassA(&wc);
    wnd = CreateWindowExA(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, MJ_CLASS, "Mouse Jump",
                          WS_POPUP | WS_BORDER, x, y, w, h, NULL, NULL, wc.hInstance, NULL);
    if (wnd == NULL) {
        nb_memdc_free(&mj.shot);
        return FALSE;
    }
    ShowWindow(wnd, SW_SHOW);
    SetForegroundWindow(wnd);
    return TRUE;
}

/* The resident mousejump applet. */
class mj_app final : public nb_resident {
public:
    /*
     * Makes the applet for the hot key text key.
     */
    explicit mj_app(const char *key) : nb_resident("mousejump"), hotkey(key) {}

protected:
    /*
     * Registers the hot key.
     */
    BOOL on_start(void) override { return nb_hotkey_register(wnd_, MJ_HOTKEY, hotkey, "mousejump"); }

    /*
     * Opens the picture for the hot key.
     */
    void on_hotkey(int id) override
    {
        if (id == MJ_HOTKEY)
            mj_open();
    }

private:
    const char *hotkey; /* The hot key text. */
};

/*
 * Reads "A,B" into two numbers. Returns FALSE on error.
 */
static BOOL mj_pair(const char *text, long *a, long *b)
{
    char *end;

    *a = strtol(text, &end, 10);
    if (*end != ',')
        return FALSE;
    *b = strtol(end + 1, &end, 10);
    return *end == '\0';
}

/*
 * Writes the usage text and returns 2.
 */
static int mj_usage(void)
{
    fprintf(stderr, "Usage: mousejump\n"
                    "       mousejump -r [-k hotkey]\n"
                    "       mousejump -x\n"
                    "       mousejump -p X,Y W,H SW,SH\n");
    return 2;
}

/*
 * Entry function of the "mousejump" applet.
 */
int nb_applet_mousejump(int argc, char **argv)
{
    struct nb_getopt go;
    const char *key = "Win+Shift+J";
    BOOL resident = FALSE;
    int c;

    memset(&mj, 0, sizeof mj);
    if (argc == 2 && strcmp(argv[1], "-x") == 0)
        return nb_resident::stop("mousejump");
    if (argc == 5 && strcmp(argv[1], "-p") == 0) {
        long px, py, w, h, sx, sy;
        RECT vs;
        POINT p;
        if (!mj_pair(argv[2], &px, &py) || !mj_pair(argv[3], &w, &h) || !mj_pair(argv[4], &sx, &sy) ||
            w <= 0 || h <= 0 || sx <= 0 || sy <= 0)
            return mj_usage();
        SetRect(&vs, 0, 0, (int)sx, (int)sy);
        p.x = px;
        p.y = py;
        p = mj_map(p, (int)w, (int)h, &vs);
        printf("%ld,%ld\n", (long)p.x, (long)p.y);
        return 0;
    }
    memset(&go, 0, sizeof go);
    while ((c = nb_getopt(argc, argv, "rk:", &go)) != -1) {
        if (c == 'r')
            resident = TRUE;
        else if (c == 'k')
            key = go.arg;
        else
            return mj_usage();
    }
    if (go.index != argc)
        return mj_usage();
    if (resident) {
        mj.resident = TRUE;
        mj_app app(key);
        return app.run("neobox mousejump");
    }
    if (!mj_open()) {
        fprintf(stderr, "mousejump: cannot open the window\n");
        return 1;
    }
    nb_message_loop();
    return 0;
}
