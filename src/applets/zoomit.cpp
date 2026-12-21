/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * zoomit.cpp - The "zoomit" applet. A screen tool for presentations:
 * it magnifies the screen, lets you draw on it, and shows a break
 * timer.
 *
 * The functions are the same as those of ZoomIt (zoom, draw, break and
 * recording; no LiveZoom or typing).
 *
 * Usage: zoomit            Stay in the notification area. The hot keys
 *                          are CTRL+1 (zoom), CTRL+2 (draw), CTRL+3
 *                          (break timer) and CTRL+5 (start or stop a
 *                          GIF recording on the desktop).
 *        zoomit -z         Zoom now, then stop.
 *        zoomit -d         Draw now, then stop.
 *        zoomit -b [min]   Show the break timer now (default 10
 *                          minutes), then stop.
 *        zoomit -t         Test: make one zoom picture and one break
 *                          picture in memory, then stop. For the tests.
 *        zoomit -r FILE [-s sec] [-f fps] [-c codec] [-a X,Y,W,H | -p]
 *                          Record the screen to FILE (.gif or .avi)
 *                          until ESC or the time ends. -a records a
 *                          part, -p lets you drag the part. The AVI
 *                          frames have no compression, unless -c gives
 *                          a codec (for example MSVC).
 *
 * Zoom: move the mouse to move the view. The mouse wheel or the UP and
 * DOWN keys change the zoom. A left click starts to draw.
 * Draw: hold the left button to draw. Keys: R red, G green, B blue,
 * Y yellow, O orange, P pink, W white board, K black board, E erase
 * all, CTRL+Z undo the last line, + and - change the pen width.
 * ESC or the right button stops.
 * Break: ESC stops. The time shows in red after the end.
 *
 * The applet uses the primary screen only.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>
#include <shellapi.h>

#include "../applet.h"
#include "../lib/nbhotkey.h"
#include "../lib/nbrecord.h"
#include "../lib/nbscreen.h"
#include "../lib/nbutil.h"

#define ZI_CLASS "neobox.zoomit"
#define ZI_TRAY_MSG (WM_APP + 1)
#define ZI_HOTKEY_ZOOM 1
#define ZI_HOTKEY_DRAW 2
#define ZI_HOTKEY_BREAK 3
#define ZI_HOTKEY_RECORD 5
#define ZI_RECORD_TIMER 2
#define ZI_RECORD_FPS 10
#define ZI_MENU_ZOOM 101
#define ZI_MENU_DRAW 102
#define ZI_MENU_BREAK 103
#define ZI_MENU_EXIT 104
#define ZI_MENU_RECORD 105
#define ZI_TIMER 1

/* The modes of the overlay window. */
enum zi_mode { ZI_NONE, ZI_ZOOM, ZI_DRAW, ZI_BREAK };

/* The state of the applet. */
static struct {
    HINSTANCE inst;
    HWND tray_wnd;     /* The hidden window for the tray icon. */
    HWND overlay;      /* The full-screen window, or NULL. */
    enum zi_mode mode;
    BOOL one_shot;     /* Stop after the overlay closes. */
    int w, h;          /* The size of the screen. */
    struct nb_memdc cap;  /* The screen picture, with the drawing on it. */
    struct nb_memdc orig; /* The screen picture without the drawing. */
    struct nb_memdc undo; /* The picture before the last line. */
    double zoom;       /* 1.0 to 8.0. */
    POINT center;      /* The center of the view, in screen pixels. */
    POINT view;        /* The top-left of the view when drawing. */
    BOOL drawing;      /* The left button is down. */
    POINT last;        /* The last point of the line, in screen pixels. */
    COLORREF color;
    int pen;           /* The pen width in screen pixels. */
    DWORD break_end;   /* GetTickCount at the end of the break. */
    DWORD break_minutes;
} zi;

/*
 * Copies the screen into the capture pictures. Returns FALSE on
 * failure.
 */
static BOOL zi_capture(void)
{
    if (!nb_memdc_capture(&zi.orig))
        return FALSE;
    zi.w = zi.orig.w;
    zi.h = zi.orig.h;
    if (!nb_memdc_make(&zi.cap, zi.w, zi.h) || !nb_memdc_make(&zi.undo, zi.w, zi.h))
        return FALSE;
    BitBlt(zi.cap.dc, 0, 0, zi.w, zi.h, zi.orig.dc, 0, 0, SRCCOPY);
    BitBlt(zi.undo.dc, 0, 0, zi.w, zi.h, zi.orig.dc, 0, 0, SRCCOPY);
    return TRUE;
}

/*
 * Releases the capture pictures.
 */
static void zi_release(void)
{
    nb_memdc_free(&zi.cap);
    nb_memdc_free(&zi.orig);
    nb_memdc_free(&zi.undo);
}

/*
 * Calculates the top-left point of the view from the center and the
 * zoom, and keeps the view on the screen.
 */
static void zi_update_view(void)
{
    int vw = (int)(zi.w / zi.zoom), vh = (int)(zi.h / zi.zoom);

    zi.view.x = zi.center.x - vw / 2;
    zi.view.y = zi.center.y - vh / 2;
    if (zi.view.x < 0)
        zi.view.x = 0;
    if (zi.view.y < 0)
        zi.view.y = 0;
    if (zi.view.x + vw > zi.w)
        zi.view.x = zi.w - vw;
    if (zi.view.y + vh > zi.h)
        zi.view.y = zi.h - vh;
}

/*
 * Converts a point of the window into a point of the screen picture.
 */
static POINT zi_to_picture(int x, int y)
{
    POINT p;

    p.x = zi.view.x + (int)(x / zi.zoom);
    p.y = zi.view.y + (int)(y / zi.zoom);
    return p;
}

/*
 * Draws the zoomed picture into the DC dc (zi.w x zi.h).
 */
static void zi_paint_zoom(HDC dc)
{
    int vw = (int)(zi.w / zi.zoom), vh = (int)(zi.h / zi.zoom);

    SetStretchBltMode(dc, COLORONCOLOR);
    StretchBlt(dc, 0, 0, zi.w, zi.h, zi.cap.dc, zi.view.x, zi.view.y, vw, vh, SRCCOPY);
}

/*
 * Draws the break timer into the DC dc (zi.w x zi.h).
 */
static void zi_paint_break(HDC dc)
{
    RECT rc;
    HBRUSH bg = CreateSolidBrush(RGB(16, 16, 16));
    HFONT font = CreateFontA(-(zi.h / 5), 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, 0,
                             0, "Arial");
    HFONT old;
    LONG left = (LONG)(zi.break_end - GetTickCount());
    long secs = left >= 0 ? (left + 999) / 1000 : (-left) / 1000;
    char text[32];

    SetRect(&rc, 0, 0, zi.w, zi.h);
    FillRect(dc, &rc, bg);
    DeleteObject(bg);
    old = (HFONT)SelectObject(dc, font);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, left >= 0 ? RGB(240, 240, 240) : RGB(230, 40, 40));
    sprintf(text, "%s%ld:%02ld", left >= 0 ? "" : "-", secs / 60, secs % 60);
    DrawTextA(dc, text, -1, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    SelectObject(dc, old);
    DeleteObject(font);
}

/*
 * Paints the overlay window. Uses a memory DC so that the picture does
 * not flicker.
 */
static void zi_paint(HWND wnd)
{
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(wnd, &ps);
    HDC mem = CreateCompatibleDC(dc);
    HBITMAP bmp = CreateCompatibleBitmap(dc, zi.w, zi.h);
    HBITMAP old = (HBITMAP)SelectObject(mem, bmp);

    if (zi.mode == ZI_BREAK)
        zi_paint_break(mem);
    else
        zi_paint_zoom(mem);
    BitBlt(dc, 0, 0, zi.w, zi.h, mem, 0, 0, SRCCOPY);
    SelectObject(mem, old);
    DeleteObject(bmp);
    DeleteDC(mem);
    EndPaint(wnd, &ps);
}

/*
 * Draws a line on the screen picture from zi.last to p.
 */
static void zi_line_to(POINT p)
{
    HPEN pen = CreatePen(PS_SOLID, zi.pen, zi.color);
    HPEN old = (HPEN)SelectObject(zi.cap.dc, pen);

    MoveToEx(zi.cap.dc, zi.last.x, zi.last.y, NULL);
    LineTo(zi.cap.dc, p.x, p.y);
    SelectObject(zi.cap.dc, old);
    DeleteObject(pen);
    zi.last = p;
}

/*
 * Fills the screen picture with one colour (white or black board).
 */
static void zi_board(COLORREF c)
{
    RECT rc;
    HBRUSH b = CreateSolidBrush(c);

    BitBlt(zi.undo.dc, 0, 0, zi.w, zi.h, zi.cap.dc, 0, 0, SRCCOPY);
    SetRect(&rc, 0, 0, zi.w, zi.h);
    FillRect(zi.cap.dc, &rc, b);
    DeleteObject(b);
}

/*
 * Closes the overlay window. Stops the applet in one-shot mode.
 */
static void zi_close_overlay(void)
{
    if (zi.overlay != NULL) {
        KillTimer(zi.overlay, ZI_TIMER);
        DestroyWindow(zi.overlay);
        zi.overlay = NULL;
    }
    zi_release();
    zi.mode = ZI_NONE;
    if (zi.one_shot)
        PostQuitMessage(0);
}

/*
 * Handles a key in the overlay window.
 */
static void zi_key(HWND wnd, WPARAM key)
{
    BOOL ctrl = GetKeyState(VK_CONTROL) < 0;

    if (key == VK_ESCAPE) {
        zi_close_overlay();
        return;
    }
    if (zi.mode == ZI_ZOOM && (key == VK_UP || key == VK_DOWN)) {
        zi.zoom = key == VK_UP ? zi.zoom * 1.25 : zi.zoom / 1.25;
        if (zi.zoom < 1.0)
            zi.zoom = 1.0;
        if (zi.zoom > 8.0)
            zi.zoom = 8.0;
        zi_update_view();
    } else if (zi.mode == ZI_DRAW) {
        switch (key) {
        case 'R': zi.color = RGB(255, 0, 0); break;
        case 'G': zi.color = RGB(0, 200, 0); break;
        case 'B': zi.color = RGB(0, 80, 255); break;
        case 'Y': zi.color = RGB(255, 230, 0); break;
        case 'O': zi.color = RGB(255, 140, 0); break;
        case 'P': zi.color = RGB(255, 100, 200); break;
        case 'W': zi_board(RGB(255, 255, 255)); break;
        case 'K': zi_board(RGB(0, 0, 0)); break;
        case 'E':
            BitBlt(zi.undo.dc, 0, 0, zi.w, zi.h, zi.cap.dc, 0, 0, SRCCOPY);
            BitBlt(zi.cap.dc, 0, 0, zi.w, zi.h, zi.orig.dc, 0, 0, SRCCOPY);
            break;
        case 'Z':
            if (ctrl)
                BitBlt(zi.cap.dc, 0, 0, zi.w, zi.h, zi.undo.dc, 0, 0, SRCCOPY);
            break;
        case VK_ADD:
        case VK_OEM_PLUS:
            if (zi.pen < 40)
                zi.pen++;
            break;
        case VK_SUBTRACT:
        case VK_OEM_MINUS:
            if (zi.pen > 1)
                zi.pen--;
            break;
        default:
            return;
        }
    } else {
        return;
    }
    InvalidateRect(wnd, NULL, FALSE);
}

/*
 * Window procedure of the overlay window.
 */
static LRESULT CALLBACK zi_overlay_proc(HWND wnd, UINT msg, WPARAM wp, LPARAM lp)
{
    int x = (short)LOWORD(lp), y = (short)HIWORD(lp);

    switch (msg) {
    case WM_PAINT:
        zi_paint(wnd);
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_MOUSEMOVE:
        if (zi.mode == ZI_ZOOM) {
            /* The mouse position on the window maps to the screen. */
            zi.center.x = x;
            zi.center.y = y;
            zi_update_view();
            InvalidateRect(wnd, NULL, FALSE);
        } else if (zi.mode == ZI_DRAW && zi.drawing) {
            zi_line_to(zi_to_picture(x, y));
            InvalidateRect(wnd, NULL, FALSE);
        }
        return 0;
    case WM_MOUSEWHEEL:
        if (zi.mode == ZI_ZOOM)
            zi_key(wnd, (short)HIWORD(wp) > 0 ? VK_UP : VK_DOWN);
        return 0;
    case WM_LBUTTONDOWN:
        if (zi.mode == ZI_ZOOM)
            zi.mode = ZI_DRAW;
        if (zi.mode == ZI_DRAW) {
            BitBlt(zi.undo.dc, 0, 0, zi.w, zi.h, zi.cap.dc, 0, 0, SRCCOPY);
            zi.drawing = TRUE;
            zi.last = zi_to_picture(x, y);
            SetCapture(wnd);
        }
        return 0;
    case WM_LBUTTONUP:
        if (zi.drawing) {
            zi.drawing = FALSE;
            ReleaseCapture();
        }
        return 0;
    case WM_RBUTTONUP:
        if (zi.mode != ZI_BREAK)
            zi_close_overlay();
        return 0;
    case WM_KEYDOWN:
        zi_key(wnd, wp);
        return 0;
    case WM_TIMER:
        InvalidateRect(wnd, NULL, FALSE);
        return 0;
    default:
        return DefWindowProcA(wnd, msg, wp, lp);
    }
}

/*
 * Opens the overlay window in the mode mode. Returns FALSE on failure.
 */
static BOOL zi_open(enum zi_mode mode)
{
    POINT cursor;

    if (zi.overlay != NULL)
        return TRUE;
    if (mode != ZI_BREAK) {
        if (!zi_capture()) {
            zi_release();
            return FALSE;
        }
    } else {
        zi.w = GetSystemMetrics(SM_CXSCREEN);
        zi.h = GetSystemMetrics(SM_CYSCREEN);
        zi.break_end = GetTickCount() + zi.break_minutes * 60000UL;
    }
    zi.mode = mode;
    zi.zoom = mode == ZI_ZOOM ? 2.0 : 1.0;
    GetCursorPos(&cursor);
    zi.center = cursor;
    zi_update_view();
    zi.overlay = nb_overlay_window(ZI_CLASS, zi_overlay_proc);
    if (zi.overlay == NULL) {
        zi_release();
        zi.mode = ZI_NONE;
        return FALSE;
    }
    if (mode == ZI_BREAK)
        SetTimer(zi.overlay, ZI_TIMER, 250, NULL);
    return TRUE;
}

/* The menu of the tray icon. */
static const struct nb_menu_item zi_menu[] = {
    {ZI_MENU_ZOOM, "&Zoom\tCtrl+1"}, {ZI_MENU_DRAW, "&Draw\tCtrl+2"},
    {ZI_MENU_BREAK, "&Break timer\tCtrl+3"}, {ZI_MENU_RECORD, "&Record\tCtrl+5"}, {0, NULL},
    {ZI_MENU_EXIT, "E&xit"}};

/* The recording of the tray mode. */
static struct {
    nb_gif_writer gif;    /* The writer of the recording. */
    nb_recorder rec;      /* The recorder. */
    BOOL on;              /* A recording runs. */
} zi_rec;

/*
 * Makes the file name of a tray recording on the desktop:
 * zoomit-YYYYMMDD-HHMMSS.gif. Uses the current folder if the desktop
 * is not known.
 */
static void zi_record_path(char *path, size_t size)
{
    typedef BOOL(WINAPI * folder_fn)(HWND, char *, int, BOOL);
    folder_fn fn = (folder_fn)(void *)nb_proc("shell32.dll", "SHGetSpecialFolderPathA");
    char dir[MAX_PATH] = ".";
    SYSTEMTIME t;

    /* CSIDL_DESKTOPDIRECTORY is 0x10. */
    if (fn != NULL && !fn(NULL, dir, 0x10, FALSE))
        lstrcpyA(dir, ".");
    GetLocalTime(&t);
    snprintf(path, size, "%s\\zoomit-%04u%02u%02u-%02u%02u%02u.gif", dir, t.wYear, t.wMonth, t.wDay,
                t.wHour, t.wMinute, t.wSecond);
}

/*
 * Starts or stops the tray recording of the primary screen. The timer
 * of wnd adds the frames.
 */
static void zi_record_toggle(HWND wnd)
{
    char path[MAX_PATH];
    RECT r;

    if (zi_rec.on) {
        KillTimer(wnd, ZI_RECORD_TIMER);
        zi_rec.rec.stop();
        zi_rec.on = FALSE;
        MessageBeep(MB_OK);
        return;
    }
    zi_record_path(path, sizeof path);
    SetRect(&r, 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN));
    if (zi_rec.rec.start(&zi_rec.gif, path, &r, ZI_RECORD_FPS) != NO_ERROR) {
        MessageBeep(MB_ICONHAND);
        return;
    }
    zi_rec.on = TRUE;
    SetTimer(wnd, ZI_RECORD_TIMER, 1000 / ZI_RECORD_FPS, NULL);
}

/*
 * Window procedure of the hidden window that owns the tray icon and
 * the hot keys.
 */
static LRESULT CALLBACK zi_tray_proc(HWND wnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_HOTKEY:
        if (wp == ZI_HOTKEY_ZOOM)
            zi_open(ZI_ZOOM);
        else if (wp == ZI_HOTKEY_DRAW)
            zi_open(ZI_DRAW);
        else if (wp == ZI_HOTKEY_BREAK)
            zi_open(ZI_BREAK);
        else if (wp == ZI_HOTKEY_RECORD)
            zi_record_toggle(wnd);
        return 0;
    case WM_TIMER:
        if (wp == ZI_RECORD_TIMER && zi_rec.on && !zi_rec.rec.frame())
            zi_record_toggle(wnd);
        return 0;
    case ZI_TRAY_MSG:
        if (lp == WM_RBUTTONUP || lp == WM_LBUTTONUP)
            nb_tray_menu(wnd, zi_menu, sizeof zi_menu / sizeof zi_menu[0]);
        return 0;
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case ZI_MENU_ZOOM: zi_open(ZI_ZOOM); break;
        case ZI_MENU_DRAW: zi_open(ZI_DRAW); break;
        case ZI_MENU_BREAK: zi_open(ZI_BREAK); break;
        case ZI_MENU_RECORD: zi_record_toggle(wnd); break;
        case ZI_MENU_EXIT: DestroyWindow(wnd); break;
        }
        return 0;
    case WM_DESTROY:
        if (zi_rec.on)
            zi_record_toggle(wnd);
        PostQuitMessage(0);
        return 0;
    default:
        return DefWindowProcA(wnd, msg, wp, lp);
    }
}

/*
 * Records the screen to path from the command line. area is the part,
 * or NULL to drag it (pick) or to use the primary screen. Returns the
 * exit code.
 */
static int zi_record_file(const char *path, const RECT *area, BOOL pick, unsigned long seconds, int fps,
                          const char *codec)
{
    nb_avi_writer avi(codec);
    nb_gif_writer gif;
    nb_recorder rec;
    RECT r;
    DWORD err;
    BOOL ok;

    if (area != NULL)
        r = *area;
    else if (pick) {
        if (!nb_select_rect(&r))
            return 1;
    } else
        SetRect(&r, 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN));
    err = rec.start(nb_record_writer_for(path, &avi, &gif), path, &r, fps);
    if (err != NO_ERROR) {
        nb_win_error("zoomit", "cannot start the recording", err);
        return 1;
    }
    fprintf(stderr, "zoomit: recording %ldx%ld to %s. Push ESC to stop.\n", r.right - r.left, r.bottom - r.top,
            path);
    ok = rec.run(seconds * 1000UL);
    rec.stop();
    printf("zoomit: %ld frames\n", rec.frames());
    return ok ? 0 : 1;
}

/*
 * Makes one zoom picture and one break picture in memory, and writes
 * the result. Returns the exit code.
 */
static int zi_test(void)
{
    HDC screen, mem;
    HBITMAP bmp, old;

    if (!zi_capture()) {
        fprintf(stderr, "zoomit: cannot copy the screen\n");
        zi_release();
        return 1;
    }
    zi.zoom = 2.0;
    zi.center.x = zi.w / 2;
    zi.center.y = zi.h / 2;
    zi_update_view();
    screen = GetDC(NULL);
    mem = CreateCompatibleDC(screen);
    bmp = CreateCompatibleBitmap(screen, zi.w, zi.h);
    ReleaseDC(NULL, screen);
    old = (HBITMAP)SelectObject(mem, bmp);
    zi_paint_zoom(mem);
    zi.color = RGB(255, 0, 0);
    zi.pen = 3;
    zi.last.x = 0;
    zi.last.y = 0;
    {
        POINT p = {zi.w - 1, zi.h - 1};
        zi_line_to(p);
    }
    zi.break_end = GetTickCount() + 600000UL;
    zi_paint_break(mem);
    SelectObject(mem, old);
    DeleteObject(bmp);
    DeleteDC(mem);
    zi_release();
    printf("zoomit: test ok, screen %dx%d\n", zi.w, zi.h);
    return 0;
}

/*
 * Entry function of the "zoomit" applet.
 */
int nb_applet_zoomit(int argc, char **argv)
{
    struct nb_getopt go;
    struct nb_tray tray;
    enum zi_mode now = ZI_NONE;
    BOOL test = FALSE, bad = FALSE, pick = FALSE;
    const char *record = NULL, *codec = NULL, *area_text = NULL;
    unsigned long n, seconds = 0, fps = ZI_RECORD_FPS;
    RECT area;
    int c;

    memset(&go, 0, sizeof go);
    memset(&zi, 0, sizeof zi);
    zi.break_minutes = 10;
    zi.color = RGB(255, 0, 0);
    zi.pen = 3;
    while ((c = nb_getopt(argc, argv, "zdbtr:s:f:c:a:p", &go)) != -1) {
        if (c == 'z' && now == ZI_NONE)
            now = ZI_ZOOM;
        else if (c == 'd' && now == ZI_NONE)
            now = ZI_DRAW;
        else if (c == 'b' && now == ZI_NONE)
            now = ZI_BREAK;
        else if (c == 't')
            test = TRUE;
        else if (c == 'r')
            record = go.arg;
        else if (c == 's')
            bad |= !nb_parse_ulong(go.arg, &seconds) || seconds > 86400;
        else if (c == 'f')
            bad |= !nb_parse_ulong(go.arg, &fps) || fps < 1 || fps > 60;
        else if (c == 'c')
            codec = go.arg;
        else if (c == 'a')
            area_text = go.arg;
        else if (c == 'p')
            pick = TRUE;
        else
            bad = TRUE;
    }
    if (area_text != NULL) {
        long v[4];
        char *p = (char *)area_text;
        for (c = 0; c < 4 && !bad; c++) {
            v[c] = strtol(p, &p, 10);
            if (c < 3 && *p++ != ',')
                bad = TRUE;
        }
        if (bad || *p != '\0' || v[2] <= 0 || v[3] <= 0)
            bad = TRUE;
        else
            SetRect(&area, (int)v[0], (int)v[1], (int)(v[0] + v[2]), (int)(v[1] + v[3]));
    }
    /* The recording options need -r, and -r goes with no other mode. */
    if (record == NULL ? (seconds != 0 || fps != ZI_RECORD_FPS || codec != NULL || area_text != NULL || pick)
                       : (now != ZI_NONE || test || (area_text != NULL && pick) ||
                          (codec != NULL && strlen(codec) != 4)))
        bad = TRUE;
    if (!bad && now == ZI_BREAK && go.index < argc) {
        if (nb_parse_ulong(argv[go.index], &n) && n >= 1 && n <= 999) {
            zi.break_minutes = n;
            go.index++;
        } else {
            bad = TRUE;
        }
    }
    if (bad || go.index < argc || (test && now != ZI_NONE)) {
        fprintf(stderr, "Usage: zoomit [-z | -d | -b [minutes] | -t]\n"
                        "       zoomit -r FILE [-s sec] [-f fps] [-c codec] [-a X,Y,W,H | -p]\n"
                        "  (none)  Stay in the tray. CTRL+1 zoom, CTRL+2 draw, CTRL+3 break,\n"
                        "          CTRL+5 record.\n"
                        "  -z      Zoom now.\n"
                        "  -d      Draw now.\n"
                        "  -b      Show the break timer now (default 10 minutes).\n"
                        "  -t      Test the pictures in memory.\n"
                        "  -r      Record to a .gif or .avi file until ESC.\n");
        return 2;
    }
    if (test)
        return zi_test();
    if (record != NULL)
        return zi_record_file(record, area_text != NULL ? &area : NULL, pick, seconds, (int)fps, codec);

    zi.inst = GetModuleHandleA(NULL);
    if (now != ZI_NONE) {
        zi.one_shot = TRUE;
        if (!zi_open(now)) {
            fprintf(stderr, "zoomit: cannot open the window\n");
            return 1;
        }
    } else {
        if (!nb_single_instance("neobox.zoomit.instance")) {
            fprintf(stderr, "zoomit: it is already running\n");
            return 1;
        }
        zi.tray_wnd = nb_hidden_window(ZI_CLASS ".tray", zi_tray_proc);
        if (zi.tray_wnd == NULL) {
            fprintf(stderr, "zoomit: cannot open the window\n");
            return 1;
        }
        if (!nb_hotkey_register(zi.tray_wnd, ZI_HOTKEY_ZOOM, "Ctrl+1", "zoomit") ||
            !nb_hotkey_register(zi.tray_wnd, ZI_HOTKEY_DRAW, "Ctrl+2", "zoomit") ||
            !nb_hotkey_register(zi.tray_wnd, ZI_HOTKEY_BREAK, "Ctrl+3", "zoomit") ||
            !nb_hotkey_register(zi.tray_wnd, ZI_HOTKEY_RECORD, "Ctrl+5", "zoomit"))
            fprintf(stderr, "zoomit: use the tray menu for the other functions\n");
        nb_tray_add(&tray, zi.tray_wnd, ZI_TRAY_MSG, "neobox zoomit (Ctrl+1, Ctrl+2, Ctrl+3, Ctrl+5)");
    }

    nb_message_loop();

    /* The hot keys end with the window; the icon needs a delete. */
    if (!zi.one_shot)
        nb_tray_remove(&tray);
    zi_release();
    return 0;
}
