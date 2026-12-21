/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * findmouse.cpp - The "findmouse" applet. Shows where the mouse is, as
 * the mouse utilities of PowerToys do: Find My Mouse, Mouse Pointer
 * Crosshairs and Mouse Highlighter.
 *
 * Usage: findmouse          Show rings around the mouse once.
 *        findmouse -x       Show crosshairs until ESC or a click.
 *        findmouse -l       Show a ring at each click until ESC.
 *        findmouse -r [-x] [-l]
 *                           Stay in the notification area. Push the
 *                           left CTRL key two times to find the mouse.
 *                           The icon menu turns the crosshairs and the
 *                           click rings on and off.
 *
 * The applet draws with XOR on the screen. Thus it needs no layered
 * windows and operates on Windows 95. A second XOR removes the marks.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbmonitor.h"
#include "../lib/nbscreen.h"
#include "../lib/nbutil.h"

#define FM_TRAY_MSG (WM_APP + 1)
#define FM_MENU_FIND 101
#define FM_MENU_CROSS 102
#define FM_MENU_CLICKS 103
#define FM_MENU_EXIT 104
#define FM_TICK 15          /* Milliseconds between two checks. */
#define FM_DOUBLE_MS 400    /* The longest time between two CTRL pushes. */
#define FM_RING_MS 300      /* The time that a click ring stays. */

/* The state of the applet. */
static struct {
    BOOL cross;          /* The crosshairs are on. */
    BOOL clicks;         /* The click rings are on. */
    BOOL cross_drawn;    /* The crosshairs are on the screen now. */
    POINT cross_at;      /* Where the crosshairs are. */
    BOOL ring_drawn;     /* A click ring is on the screen now. */
    POINT ring_at;       /* Where the click ring is. */
    DWORD ring_end;      /* When the click ring goes. */
    BOOL buttons;        /* A mouse button was down at the last check. */
    BOOL ctrl;           /* The left CTRL key was down at the last check. */
    BOOL other_key;      /* Another key went down after the first CTRL push. */
    DWORD ctrl_up;       /* When the left CTRL key went up last. */
    BOOL quit;           /* Stop the loop. */
} fm;

/*
 * Draws or removes (the same call again) a ring of radius r at p with
 * XOR.
 */
static void fm_ring(POINT p, int r, int width)
{
    HDC dc = GetDC(NULL);
    HPEN pen = CreatePen(PS_SOLID, width, RGB(255, 255, 255));
    HPEN old = (HPEN)SelectObject(dc, pen);
    HBRUSH oldb = (HBRUSH)SelectObject(dc, GetStockObject(NULL_BRUSH));
    int rop = SetROP2(dc, R2_XORPEN);

    Ellipse(dc, p.x - r, p.y - r, p.x + r, p.y + r);
    SetROP2(dc, rop);
    SelectObject(dc, oldb);
    SelectObject(dc, old);
    DeleteObject(pen);
    ReleaseDC(NULL, dc);
}

/*
 * Draws or removes (the same call again) the crosshairs at p with XOR.
 */
static void fm_cross(POINT p)
{
    HDC dc = GetDC(NULL);
    HPEN pen = CreatePen(PS_SOLID, 3, RGB(255, 255, 255));
    HPEN old = (HPEN)SelectObject(dc, pen);
    int rop = SetROP2(dc, R2_XORPEN);
    RECT all;

    /* The lines go across all monitors. */
    nb_virtual_screen(&all);
    /* Leave a gap around the pointer, so that it stays visible. */
    MoveToEx(dc, all.left, p.y, NULL);
    LineTo(dc, p.x - 12, p.y);
    MoveToEx(dc, p.x + 12, p.y, NULL);
    LineTo(dc, all.right, p.y);
    MoveToEx(dc, p.x, all.top, NULL);
    LineTo(dc, p.x, p.y - 12);
    MoveToEx(dc, p.x, p.y + 12, NULL);
    LineTo(dc, p.x, all.bottom);
    SetROP2(dc, rop);
    SelectObject(dc, old);
    DeleteObject(pen);
    ReleaseDC(NULL, dc);
}

/*
 * Shows rings that close in on the mouse pointer.
 */
static void fm_find(void)
{
    POINT p;
    int r;

    for (r = 240; r >= 20; r -= 10) {
        GetCursorPos(&p);
        fm_ring(p, r, 4);
        if (r > 140)
            fm_ring(p, r - 120, 2);
        Sleep(FM_TICK);
        fm_ring(p, r, 4);
        if (r > 140)
            fm_ring(p, r - 120, 2);
    }
}

/*
 * Removes the marks that are on the screen.
 */
static void fm_clear(void)
{
    if (fm.cross_drawn)
        fm_cross(fm.cross_at);
    if (fm.ring_drawn)
        fm_ring(fm.ring_at, 20, 3);
    fm.cross_drawn = FALSE;
    fm.ring_drawn = FALSE;
}

/*
 * One check: moves the crosshairs, shows and removes click rings, and
 * finds a double push of the left CTRL key. Returns TRUE if the user
 * asks for a find.
 */
static BOOL fm_tick(void)
{
    BOOL ctrl = (GetAsyncKeyState(VK_LCONTROL) & 0x8000) != 0;
    BOOL buttons = (GetAsyncKeyState(VK_LBUTTON) & 0x8000) ||
                   (GetAsyncKeyState(VK_RBUTTON) & 0x8000);
    BOOL find = FALSE;
    DWORD now = GetTickCount();
    POINT p;
    int k;

    GetCursorPos(&p);
    if (fm.cross && (!fm.cross_drawn || p.x != fm.cross_at.x || p.y != fm.cross_at.y)) {
        if (fm.cross_drawn)
            fm_cross(fm.cross_at);
        fm.cross_at = p;
        fm_cross(p);
        fm.cross_drawn = TRUE;
    } else if (!fm.cross && fm.cross_drawn) {
        fm_cross(fm.cross_at);
        fm.cross_drawn = FALSE;
    }
    if (fm.ring_drawn && (long)(now - fm.ring_end) >= 0) {
        fm_ring(fm.ring_at, 20, 3);
        fm.ring_drawn = FALSE;
    }
    if (fm.clicks && buttons && !fm.buttons) {
        if (fm.ring_drawn)
            fm_ring(fm.ring_at, 20, 3);
        fm.ring_at = p;
        fm_ring(p, 20, 3);
        fm.ring_drawn = TRUE;
        fm.ring_end = now + FM_RING_MS;
    }
    fm.buttons = buttons;
    /* A find needs two pushes of the left CTRL key alone. */
    for (k = 0x08; k <= 0xFE && !fm.other_key && (fm.ctrl || fm.ctrl_up != 0); k++)
        if (k != VK_CONTROL && k != VK_LCONTROL && k != VK_LBUTTON && k != VK_RBUTTON &&
            (GetAsyncKeyState(k) & 0x8000))
            fm.other_key = TRUE;
    if (ctrl && !fm.ctrl) {
        if (!fm.other_key && fm.ctrl_up != 0 && now - fm.ctrl_up <= FM_DOUBLE_MS) {
            find = TRUE;
            fm.ctrl_up = 0;
        }
    } else if (!ctrl && fm.ctrl) {
        fm.ctrl_up = fm.other_key ? 0 : now;
        fm.other_key = FALSE;
    }
    fm.ctrl = ctrl;
    return find;
}

/* The menu of the tray icon. */
static const struct nb_menu_item fm_menu[] = {
    {FM_MENU_FIND, "&Find the mouse\tCtrl, Ctrl"},
    {FM_MENU_CROSS, "Turn the &crosshairs on or off"},
    {FM_MENU_CLICKS, "Turn the c&lick rings on or off"},
    {0, NULL},
    {FM_MENU_EXIT, "E&xit"},
};

/*
 * Window procedure of the hidden window that owns the tray icon.
 */
static LRESULT CALLBACK fm_proc(HWND wnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case FM_TRAY_MSG:
        if (lp == WM_RBUTTONUP || lp == WM_LBUTTONUP)
            nb_tray_menu(wnd, fm_menu, sizeof fm_menu / sizeof fm_menu[0]);
        return 0;
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case FM_MENU_FIND: fm_find(); break;
        case FM_MENU_CROSS: fm.cross = !fm.cross; break;
        case FM_MENU_CLICKS: fm.clicks = !fm.clicks; break;
        case FM_MENU_EXIT: fm.quit = TRUE; break;
        }
        return 0;
    default:
        return DefWindowProcA(wnd, msg, wp, lp);
    }
}

/*
 * Runs the checks until ESC, a click (one_click) or the Exit command.
 * With resident, a double push of CTRL finds the mouse and ESC does
 * not stop.
 */
static void fm_loop(BOOL resident, BOOL one_click)
{
    BOOL esc_was = TRUE, click_was = TRUE;

    while (!fm.quit) {
        MSG msg;
        BOOL esc = (GetAsyncKeyState(VK_ESCAPE) & 0x8000) != 0;
        BOOL click = (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0;
        while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageA(&msg);
        }
        if (fm_tick() && resident) {
            fm_clear();
            fm_find();
        }
        if (!resident && ((esc && !esc_was) || (one_click && click && !click_was)))
            break;
        esc_was = esc;
        click_was = click;
        Sleep(FM_TICK);
    }
    fm_clear();
}

/*
 * Entry function of the "findmouse" applet.
 */
int nb_applet_findmouse(int argc, char **argv)
{
    struct nb_getopt go;
    struct nb_tray tray;
    BOOL resident = FALSE, bad = FALSE;
    HWND wnd;
    int c;

    memset(&go, 0, sizeof go);
    memset(&fm, 0, sizeof fm);
    while ((c = nb_getopt(argc, argv, "xlr", &go)) != -1) {
        if (c == 'x')
            fm.cross = TRUE;
        else if (c == 'l')
            fm.clicks = TRUE;
        else if (c == 'r')
            resident = TRUE;
        else
            bad = TRUE;
    }
    if (bad || go.index < argc || (!resident && fm.cross && fm.clicks)) {
        fprintf(stderr, "Usage: findmouse [-x | -l]\n"
                        "       findmouse -r [-x] [-l]\n");
        return 2;
    }
    if (!resident) {
        if (fm.cross || fm.clicks) {
            fprintf(stderr, "Push ESC to stop%s.\n", fm.cross ? " (or click)" : "");
            fm_loop(FALSE, fm.cross);
        } else {
            fm_find();
        }
        return 0;
    }
    if (!nb_single_instance("neobox.findmouse.instance")) {
        fprintf(stderr, "findmouse: it is already running\n");
        return 1;
    }
    wnd = nb_hidden_window("neobox.findmouse", fm_proc);
    if (wnd == NULL) {
        fprintf(stderr, "findmouse: cannot open the window\n");
        return 1;
    }
    nb_tray_add(&tray, wnd, FM_TRAY_MSG, "neobox findmouse (Ctrl, Ctrl)");
    fm_loop(TRUE, FALSE);
    nb_tray_remove(&tray);
    DestroyWindow(wnd);
    return 0;
}
