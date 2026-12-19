/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * zoomit.cpp - The "zoomit" applet. A screen tool for presentations:
 * it magnifies the screen, lets you draw on it, and shows a break
 * timer.
 *
 * The functions are the same as those of ZoomIt (zoom, draw and break;
 * no LiveZoom, typing or recording).
 *
 * Usage: zoomit            Stay in the notification area. The hot keys
 *                          are CTRL+1 (zoom), CTRL+2 (draw) and CTRL+3
 *                          (break timer).
 *        zoomit -z         Zoom now, then stop.
 *        zoomit -d         Draw now, then stop.
 *        zoomit -b [min]   Show the break timer now (default 10
 *                          minutes), then stop.
 *        zoomit -t         Test: make one zoom picture and one break
 *                          picture in memory, then stop. For the tests.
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
#include <string.h>
#include <windows.h>
#include <shellapi.h>

#include "../applet.h"
#include "../lib/nbutil.h"

#define ZI_CLASS "neobox.zoomit"
#define ZI_TRAY_MSG (WM_APP + 1)
#define ZI_HOTKEY_ZOOM 1
#define ZI_HOTKEY_DRAW 2
#define ZI_HOTKEY_BREAK 3
#define ZI_MENU_ZOOM 101
#define ZI_MENU_DRAW 102
#define ZI_MENU_BREAK 103
#define ZI_MENU_EXIT 104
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
    HDC cap_dc;        /* The screen picture, with the drawing on it. */
    HBITMAP cap_bmp, cap_old;
    HDC orig_dc;       /* The screen picture without the drawing. */
    HBITMAP orig_bmp, orig_old;
    HDC undo_dc;       /* The picture before the last line. */
    HBITMAP undo_bmp, undo_old;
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
 * Makes a memory DC with a bitmap of the screen size. Returns FALSE if
 * there is not sufficient memory.
 */
static BOOL zi_make_dc(HDC *dc, HBITMAP *bmp, HBITMAP *old)
{
    HDC screen = GetDC(NULL);

    *dc = CreateCompatibleDC(screen);
    *bmp = CreateCompatibleBitmap(screen, zi.w, zi.h);
    ReleaseDC(NULL, screen);
    if (*dc == NULL || *bmp == NULL) {
        if (*dc != NULL)
            DeleteDC(*dc);
        if (*bmp != NULL)
            DeleteObject(*bmp);
        *dc = NULL;
        *bmp = NULL;
        return FALSE;
    }
    *old = (HBITMAP)SelectObject(*dc, *bmp);
    return TRUE;
}

/*
 * Releases a memory DC from zi_make_dc.
 */
static void zi_free_dc(HDC *dc, HBITMAP *bmp, HBITMAP old)
{
    if (*dc != NULL) {
        SelectObject(*dc, old);
        DeleteDC(*dc);
        DeleteObject(*bmp);
    }
    *dc = NULL;
    *bmp = NULL;
}

/*
 * Copies the screen into the capture pictures. Returns FALSE on
 * failure.
 */
static BOOL zi_capture(void)
{
    HDC screen;

    zi.w = GetSystemMetrics(SM_CXSCREEN);
    zi.h = GetSystemMetrics(SM_CYSCREEN);
    if (!zi_make_dc(&zi.cap_dc, &zi.cap_bmp, &zi.cap_old) ||
        !zi_make_dc(&zi.orig_dc, &zi.orig_bmp, &zi.orig_old) ||
        !zi_make_dc(&zi.undo_dc, &zi.undo_bmp, &zi.undo_old))
        return FALSE;
    screen = GetDC(NULL);
    BitBlt(zi.orig_dc, 0, 0, zi.w, zi.h, screen, 0, 0, SRCCOPY);
    ReleaseDC(NULL, screen);
    BitBlt(zi.cap_dc, 0, 0, zi.w, zi.h, zi.orig_dc, 0, 0, SRCCOPY);
    BitBlt(zi.undo_dc, 0, 0, zi.w, zi.h, zi.orig_dc, 0, 0, SRCCOPY);
    return TRUE;
}

/*
 * Releases the capture pictures.
 */
static void zi_release(void)
{
    zi_free_dc(&zi.cap_dc, &zi.cap_bmp, zi.cap_old);
    zi_free_dc(&zi.orig_dc, &zi.orig_bmp, zi.orig_old);
    zi_free_dc(&zi.undo_dc, &zi.undo_bmp, zi.undo_old);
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
    StretchBlt(dc, 0, 0, zi.w, zi.h, zi.cap_dc, zi.view.x, zi.view.y, vw, vh, SRCCOPY);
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
    HPEN old = (HPEN)SelectObject(zi.cap_dc, pen);

    MoveToEx(zi.cap_dc, zi.last.x, zi.last.y, NULL);
    LineTo(zi.cap_dc, p.x, p.y);
    SelectObject(zi.cap_dc, old);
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

    BitBlt(zi.undo_dc, 0, 0, zi.w, zi.h, zi.cap_dc, 0, 0, SRCCOPY);
    SetRect(&rc, 0, 0, zi.w, zi.h);
    FillRect(zi.cap_dc, &rc, b);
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
            BitBlt(zi.undo_dc, 0, 0, zi.w, zi.h, zi.cap_dc, 0, 0, SRCCOPY);
            BitBlt(zi.cap_dc, 0, 0, zi.w, zi.h, zi.orig_dc, 0, 0, SRCCOPY);
            break;
        case 'Z':
            if (ctrl)
                BitBlt(zi.cap_dc, 0, 0, zi.w, zi.h, zi.undo_dc, 0, 0, SRCCOPY);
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
            BitBlt(zi.undo_dc, 0, 0, zi.w, zi.h, zi.cap_dc, 0, 0, SRCCOPY);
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
    zi.overlay = CreateWindowExA(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, ZI_CLASS, "neobox zoomit",
                                 WS_POPUP, 0, 0, zi.w, zi.h, NULL, NULL, zi.inst, NULL);
    if (zi.overlay == NULL) {
        zi_release();
        zi.mode = ZI_NONE;
        return FALSE;
    }
    ShowWindow(zi.overlay, SW_SHOW);
    SetForegroundWindow(zi.overlay);
    SetFocus(zi.overlay);
    if (mode == ZI_BREAK)
        SetTimer(zi.overlay, ZI_TIMER, 250, NULL);
    return TRUE;
}

/*
 * Shows the menu of the tray icon at the mouse position.
 */
static void zi_tray_menu(HWND wnd)
{
    HMENU m = CreatePopupMenu();
    POINT p;

    AppendMenuA(m, MF_STRING, ZI_MENU_ZOOM, "&Zoom\tCtrl+1");
    AppendMenuA(m, MF_STRING, ZI_MENU_DRAW, "&Draw\tCtrl+2");
    AppendMenuA(m, MF_STRING, ZI_MENU_BREAK, "&Break timer\tCtrl+3");
    AppendMenuA(m, MF_SEPARATOR, 0, NULL);
    AppendMenuA(m, MF_STRING, ZI_MENU_EXIT, "E&xit");
    GetCursorPos(&p);
    SetForegroundWindow(wnd);
    TrackPopupMenu(m, TPM_RIGHTBUTTON, p.x, p.y, 0, wnd, NULL);
    PostMessageA(wnd, WM_NULL, 0, 0);
    DestroyMenu(m);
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
        return 0;
    case ZI_TRAY_MSG:
        if (lp == WM_RBUTTONUP || lp == WM_LBUTTONUP)
            zi_tray_menu(wnd);
        return 0;
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case ZI_MENU_ZOOM: zi_open(ZI_ZOOM); break;
        case ZI_MENU_DRAW: zi_open(ZI_DRAW); break;
        case ZI_MENU_BREAK: zi_open(ZI_BREAK); break;
        case ZI_MENU_EXIT: DestroyWindow(wnd); break;
        }
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    default:
        return DefWindowProcA(wnd, msg, wp, lp);
    }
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
    WNDCLASSA wc;
    MSG msg;
    NOTIFYICONDATAA nid;
    HANDLE mutex;
    enum zi_mode now = ZI_NONE;
    BOOL test = FALSE, bad = FALSE;
    unsigned long n;
    int c;

    memset(&go, 0, sizeof go);
    memset(&zi, 0, sizeof zi);
    zi.break_minutes = 10;
    zi.color = RGB(255, 0, 0);
    zi.pen = 3;
    while ((c = nb_getopt(argc, argv, "zdbt", &go)) != -1) {
        if (c == 'z' && now == ZI_NONE)
            now = ZI_ZOOM;
        else if (c == 'd' && now == ZI_NONE)
            now = ZI_DRAW;
        else if (c == 'b' && now == ZI_NONE)
            now = ZI_BREAK;
        else if (c == 't')
            test = TRUE;
        else
            bad = TRUE;
    }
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
                        "  (none)  Stay in the tray. CTRL+1 zoom, CTRL+2 draw, CTRL+3 break.\n"
                        "  -z      Zoom now.\n"
                        "  -d      Draw now.\n"
                        "  -b      Show the break timer now (default 10 minutes).\n"
                        "  -t      Test the pictures in memory.\n");
        return 2;
    }
    if (test)
        return zi_test();

    zi.inst = GetModuleHandleA(NULL);
    memset(&wc, 0, sizeof wc);
    wc.lpfnWndProc = zi_overlay_proc;
    wc.hInstance = zi.inst;
    wc.hCursor = LoadCursorA(NULL, IDC_CROSS);
    wc.lpszClassName = ZI_CLASS;
    RegisterClassA(&wc);

    if (now != ZI_NONE) {
        zi.one_shot = TRUE;
        if (!zi_open(now)) {
            fprintf(stderr, "zoomit: cannot open the window\n");
            return 1;
        }
    } else {
        mutex = CreateMutexA(NULL, FALSE, "neobox.zoomit.instance");
        if (mutex != NULL && GetLastError() == ERROR_ALREADY_EXISTS) {
            fprintf(stderr, "zoomit: it is already running\n");
            CloseHandle(mutex);
            return 1;
        }
        wc.lpfnWndProc = zi_tray_proc;
        wc.hCursor = LoadCursorA(NULL, IDC_ARROW);
        wc.lpszClassName = ZI_CLASS ".tray";
        RegisterClassA(&wc);
        zi.tray_wnd = CreateWindowExA(0, ZI_CLASS ".tray", "neobox zoomit", WS_POPUP, 0, 0, 0,
                                      0, NULL, NULL, zi.inst, NULL);
        if (zi.tray_wnd == NULL) {
            fprintf(stderr, "zoomit: cannot open the window\n");
            return 1;
        }
        if (!RegisterHotKey(zi.tray_wnd, ZI_HOTKEY_ZOOM, MOD_CONTROL, '1') ||
            !RegisterHotKey(zi.tray_wnd, ZI_HOTKEY_DRAW, MOD_CONTROL, '2') ||
            !RegisterHotKey(zi.tray_wnd, ZI_HOTKEY_BREAK, MOD_CONTROL, '3'))
            fprintf(stderr, "zoomit: another program uses a hot key; use the tray menu\n");
        memset(&nid, 0, sizeof nid);
        nid.cbSize = NOTIFYICONDATAA_V1_SIZE;
        nid.hWnd = zi.tray_wnd;
        nid.uID = 1;
        nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
        nid.uCallbackMessage = ZI_TRAY_MSG;
        nid.hIcon = LoadIconA(NULL, IDI_APPLICATION);
        lstrcpynA(nid.szTip, "neobox zoomit (Ctrl+1, Ctrl+2, Ctrl+3)", 64);
        Shell_NotifyIconA(NIM_ADD, &nid);
    }

    while (GetMessageA(&msg, NULL, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageA(&msg);
    }

    /* The hot keys end with the window; the icon needs a delete. */
    if (!zi.one_shot)
        Shell_NotifyIconA(NIM_DELETE, &nid);
    zi_release();
    return 0;
}
