/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * shortcuts.cpp - The "shortcuts" applet. Shows the keyboard shortcuts
 * of Windows and of neobox, as Shortcut Guide of PowerToys does.
 *
 * Usage: shortcuts            Show the shortcuts on the screen.
 *        shortcuts -l [-a]    Write the shortcuts of this Windows
 *                             version (-a: of all versions).
 *        shortcuts -r [-k hotkey]
 *                             Stay in the notification area. The hot
 *                             key (Win+Shift+Slash) shows the shortcuts.
 *                             On NT 4.0 SP3 and later, holding the Win
 *                             key for one second also shows them.
 *        shortcuts -x         Stop the running copy.
 *
 * The list has only the shortcuts of the Windows version that runs.
 * ESC, a key push or a click closes the window.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbhook.h"
#include "../lib/nbhotkey.h"
#include "../lib/nbresident.h"
#include "../lib/nbutil.h"

#define SC_CLASS "neobox.shortcuts.window"
#define SC_HOLD_MS 1000 /* The time to hold the Win key. */
#define SC_KEY_ID 1
#define SC_TIMER 1

/* One shortcut, for the Windows versions from min to max. */
struct sc_row {
    const char *keys;     /* The keys. */
    const char *text;     /* What the shortcut does. */
    unsigned min, max;    /* The first and the last version, from SC_V. */
};

/*
 * Makes a version number for the table: major, minor and build.
 */
#define SC_V(major, minor, build) (((unsigned)(major) << 24) | ((unsigned)(minor) << 16) | (unsigned)(build))
#define SC_ANY 0xFFFFFFFFu
#define SC_NEOBOX 1u /* The min of a neobox shortcut: it applies everywhere. */

/* The shortcuts. Windows 98 is 4.10 and Windows 11 is 10.0 build 22000. */
static const struct sc_row sc_rows[] = {
    {"Win", "Open the Start menu", SC_V(4, 0, 0), SC_ANY},
    {"Win+E", "Open File Explorer", SC_V(4, 0, 0), SC_ANY},
    {"Win+R", "Open the Run box", SC_V(4, 0, 0), SC_ANY},
    {"Win+F", "Search for files", SC_V(4, 0, 0), SC_V(6, 1, 65535)},
    {"Win+M", "Minimize all windows", SC_V(4, 0, 0), SC_ANY},
    {"Win+Shift+M", "Restore the minimized windows", SC_V(4, 0, 0), SC_ANY},
    {"Win+D", "Show the desktop", SC_V(4, 10, 0), SC_ANY},
    {"Win+Break", "Open the system properties", SC_V(4, 0, 0), SC_ANY},
    {"Win+Tab", "Go through the taskbar buttons", SC_V(4, 0, 0), SC_V(5, 2, 65535)},
    {"Win+Tab", "Flip 3D", SC_V(6, 0, 0), SC_V(6, 1, 65535)},
    {"Win+Tab", "Task view", SC_V(10, 0, 0), SC_ANY},
    {"Win+U", "Open the accessibility tools", SC_V(5, 0, 0), SC_ANY},
    {"Win+L", "Lock the computer", SC_V(5, 1, 0), SC_ANY},
    {"Win+Up / Win+Down", "Maximize or restore the window", SC_V(6, 1, 0), SC_ANY},
    {"Win+Left / Win+Right", "Snap the window to a side", SC_V(6, 1, 0), SC_ANY},
    {"Win+Home", "Minimize the other windows", SC_V(6, 1, 0), SC_ANY},
    {"Win+T", "Go through the taskbar programs", SC_V(6, 1, 0), SC_ANY},
    {"Win+1 to Win+9", "Open the program at that taskbar place", SC_V(6, 1, 0), SC_ANY},
    {"Win+P", "Change the projection mode", SC_V(6, 1, 0), SC_ANY},
    {"Win+X", "Open the Mobility Center", SC_V(6, 0, 0), SC_V(6, 1, 65535)},
    {"Win+X", "Open the Quick Link menu", SC_V(6, 2, 0), SC_ANY},
    {"Win+I", "Open Settings", SC_V(6, 2, 0), SC_ANY},
    {"Win+Ctrl+D", "Add a virtual desktop", SC_V(10, 0, 0), SC_ANY},
    {"Win+Ctrl+Left / Right", "Go to the next virtual desktop", SC_V(10, 0, 0), SC_ANY},
    {"Win+Shift+S", "Take a screenshot of an area", SC_V(10, 0, 15063), SC_ANY},
    {"Win+V", "Open the clipboard history", SC_V(10, 0, 17763), SC_ANY},
    {"Win+.", "Open the emoji panel", SC_V(10, 0, 16299), SC_ANY},
    {"Win+A", "Open the Action Center", SC_V(10, 0, 0), SC_V(10, 0, 21999)},
    {"Win+A", "Open Quick Settings", SC_V(10, 0, 22000), SC_ANY},
    {"Win+N", "Open the notifications", SC_V(10, 0, 22000), SC_ANY},
    {"Win+Z", "Open the snap layouts", SC_V(10, 0, 22000), SC_ANY},
    {"Alt+Tab", "Go to another window", SC_V(4, 0, 0), SC_ANY},
    {"Alt+F4", "Close the window", SC_V(4, 0, 0), SC_ANY},
    {"Ctrl+Shift+Esc", "Open Task Manager", SC_V(4, 0, 0), SC_ANY},
    {"Ctrl+1 / 2 / 3", "neobox zoomit: zoom, draw, break", SC_NEOBOX, SC_ANY},
    {"Ctrl, Ctrl", "neobox findmouse -r: find the pointer", SC_NEOBOX, SC_ANY},
    {"Win+Alt+Left / Right", "neobox zones run: zone before or after", SC_NEOBOX, SC_ANY},
    {"Win+Alt+1 to 9", "neobox zones run: go to that zone", SC_NEOBOX, SC_ANY},
    {"Win+Ctrl+T", "neobox wincmd ontop -k: pin the window on top", SC_NEOBOX, SC_ANY},
    {"Letter, Space", "neobox accent: select a letter with an accent", SC_NEOBOX, SC_ANY},
    {"Win+Shift+J", "neobox mousejump -r: jump with the pointer", SC_NEOBOX, SC_ANY},
    {"Win+Shift+H", "neobox cursorhide -r: hide the pointer", SC_NEOBOX, SC_ANY},
    {"Win+Alt+Space", "neobox cmdpal -r: open the command palette", SC_NEOBOX, SC_ANY},
    {"Win+Ctrl+Alt+V", "neobox paste -r: paste as plain text", SC_NEOBOX, SC_ANY},
    {"Win+Shift+T", "neobox textextract -r: copy the text of an area", SC_NEOBOX, SC_ANY},
    {"Win+Shift+Slash", "neobox shortcuts -r: show this list", SC_NEOBOX, SC_ANY},
};

#define SC_COUNT (sizeof sc_rows / sizeof sc_rows[0])

/*
 * Returns the version number of the Windows that runs, in the form of
 * SC_V.
 */
static unsigned sc_version(void)
{
    const struct nb_os *os = nb_os_version();

    return SC_V(os->major, os->minor, os->platform == VER_PLATFORM_WIN32_NT ? os->build & 0xFFFF : 0);
}

/*
 * Returns TRUE if the row applies to the version v.
 */
static BOOL sc_applies(const struct sc_row *r, unsigned v)
{
    return r->min == SC_NEOBOX || (v >= r->min && v <= r->max);
}

/*
 * Writes the shortcuts. all writes the rows of all versions with their
 * first version.
 */
static int sc_list(BOOL all)
{
    unsigned v = sc_version();
    size_t i;

    for (i = 0; i < SC_COUNT; i++) {
        const struct sc_row *r = &sc_rows[i];
        if (all) {
            char from[24];
            if (r->min == SC_NEOBOX)
                lstrcpyA(from, "neobox");
            else
                wsprintfA(from, "%u.%u.%u", r->min >> 24, (r->min >> 16) & 0xFF, r->min & 0xFFFF);
            printf("%-24s %-10s %s\n", r->keys, from, r->text);
        } else if (sc_applies(r, v)) {
            printf("%-24s %s\n", r->keys, r->text);
        }
    }
    return 0;
}

/*
 * Window procedure of the shortcut window. Paints the list in two
 * columns. A key or a click closes it.
 */
static LRESULT CALLBACK sc_proc(HWND wnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(wnd, &ps);
        HFONT font = CreateFontA(-16, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, 0, 0,
                                 "Tahoma");
        HFONT bold = CreateFontA(-16, 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, 0, 0,
                                 "Tahoma");
        HFONT old = (HFONT)SelectObject(dc, bold);
        unsigned v = sc_version();
        RECT cr;
        size_t i;
        int y = 16, x = 16, col_w;
        GetClientRect(wnd, &cr);
        col_w = (cr.right - 32) / 2;
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, RGB(255, 255, 255));
        TextOutA(dc, x, y, "Keyboard shortcuts", 18);
        y += 32;
        for (i = 0; i < SC_COUNT; i++) {
            const struct sc_row *r = &sc_rows[i];
            if (!sc_applies(r, v))
                continue;
            if (y > cr.bottom - 28) {
                y = 48;
                x += col_w;
            }
            SelectObject(dc, bold);
            SetTextColor(dc, RGB(120, 200, 255));
            TextOutA(dc, x, y, r->keys, lstrlenA(r->keys));
            SelectObject(dc, font);
            SetTextColor(dc, RGB(255, 255, 255));
            TextOutA(dc, x + 190, y, r->text, lstrlenA(r->text));
            y += 22;
        }
        SelectObject(dc, old);
        DeleteObject(font);
        DeleteObject(bold);
        EndPaint(wnd, &ps);
        return 0;
    }
    case WM_KEYDOWN:
    case WM_SYSKEYDOWN:
    case WM_LBUTTONDOWN:
    case WM_RBUTTONDOWN:
    case WM_KILLFOCUS:
        DestroyWindow(wnd);
        return 0;
    case WM_DESTROY:
        if (GetWindowLongPtrA(wnd, GWLP_USERDATA) == 0)
            PostQuitMessage(0);
        return 0;
    default:
        return DefWindowProcA(wnd, msg, wp, lp);
    }
}

/*
 * Opens the shortcut window in the middle of the primary screen.
 * resident makes the window close without the end of the message
 * loop. Returns the window, or NULL.
 */
static HWND sc_show(BOOL resident)
{
    WNDCLASSA wc;
    int sw = GetSystemMetrics(SM_CXSCREEN), sh = GetSystemMetrics(SM_CYSCREEN);
    int w = sw > 1100 ? 1000 : sw - 40, h = sh > 760 ? 680 : sh - 40;
    HWND wnd;

    memset(&wc, 0, sizeof wc);
    wc.lpfnWndProc = sc_proc;
    wc.hInstance = GetModuleHandleA(NULL);
    wc.hCursor = LoadCursorA(NULL, IDC_ARROW);
    wc.hbrBackground = CreateSolidBrush(RGB(32, 32, 32));
    wc.lpszClassName = SC_CLASS;
    RegisterClassA(&wc);
    wnd = CreateWindowExA(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, SC_CLASS, "Keyboard shortcuts",
                          WS_POPUP | WS_BORDER, (sw - w) / 2, (sh - h) / 2, w, h, NULL, NULL,
                          wc.hInstance, NULL);
    if (wnd == NULL)
        return NULL;
    SetWindowLongPtrA(wnd, GWLP_USERDATA, resident);
    ShowWindow(wnd, SW_SHOW);
    SetForegroundWindow(wnd);
    SetFocus(wnd);
    return wnd;
}

/* The resident shortcuts applet. */
class sc_app final : public nb_resident, public nb_input_listener {
public:
    /*
     * Makes the applet for the hot key text key.
     */
    explicit sc_app(const char *key)
        : nb_resident("shortcuts"), nb_input_listener(NB_HOOK_KEYBOARD), hotkey(key)
    {
    }

protected:
    /*
     * Registers the hot key and starts the hook if Windows has one.
     */
    BOOL on_start(void) override;

    /*
     * Shows the window for the hot key.
     */
    void on_hotkey(int id) override;

    /*
     * Shows the window when the Win key stayed down long enough.
     */
    void on_timer(UINT_PTR id) override;

    /*
     * Starts the timer at a Win push, and stops it at any other key.
     */
    BOOL on_input(const nb_input_event &e) override;

private:
    const char *hotkey; /* The hot key text. */
    BOOL win_down = FALSE; /* The Win key is down alone. */
};

/*
 * Registers the hot key and starts the hook if Windows has one.
 */
BOOL sc_app::on_start(void)
{
    if (!nb_hotkey_register(wnd_, SC_KEY_ID, hotkey, "shortcuts"))
        return FALSE;
    nb_hook_add(this);
    if (!nb_hook_start(wnd_))
        fprintf(stderr, "shortcuts: hold Win is not available; use %s\n", hotkey);
    return TRUE;
}

/*
 * Shows the window for the hot key.
 */
void sc_app::on_hotkey(int id)
{
    if (id == SC_KEY_ID)
        sc_show(TRUE);
}

/*
 * Shows the window when the Win key stayed down long enough.
 */
void sc_app::on_timer(UINT_PTR id)
{
    KillTimer(wnd_, id);
    if (id == SC_TIMER && win_down && FindWindowA(SC_CLASS, NULL) == NULL)
        sc_show(TRUE);
}

/*
 * Starts the timer at a Win push, and stops it at any other key.
 */
BOOL sc_app::on_input(const nb_input_event &e)
{
    BOOL down = e.msg == WM_KEYDOWN || e.msg == WM_SYSKEYDOWN;

    if (e.vk == VK_LWIN || e.vk == VK_RWIN) {
        if (down && !win_down) {
            win_down = TRUE;
            SetTimer(wnd_, SC_TIMER, SC_HOLD_MS, NULL);
        } else if (!down) {
            win_down = FALSE;
            KillTimer(wnd_, SC_TIMER);
            /* Close the window when the Win key goes up. */
            HWND w = FindWindowA(SC_CLASS, NULL);
            if (w != NULL)
                DestroyWindow(w);
        }
    } else if (down && win_down) {
        win_down = FALSE;
        KillTimer(wnd_, SC_TIMER);
    }
    return FALSE;
}

/*
 * Entry function of the "shortcuts" applet.
 */
int nb_applet_shortcuts(int argc, char **argv)
{
    struct nb_getopt go;
    BOOL list = FALSE, all = FALSE, resident = FALSE;
    const char *key = "Win+Shift+Slash";
    int c;

    if (argc == 2 && strcmp(argv[1], "-x") == 0)
        return nb_resident::stop("shortcuts");
    memset(&go, 0, sizeof go);
    while ((c = nb_getopt(argc, argv, "lark:", &go)) != -1) {
        switch (c) {
        case 'l': list = TRUE; break;
        case 'a': all = TRUE; break;
        case 'r': resident = TRUE; break;
        case 'k': key = go.arg; break;
        default: go.index = argc + 1; break;
        }
    }
    if (go.index != argc || (all && !list) || (list && resident)) {
        fprintf(stderr, "Usage: shortcuts\n"
                        "       shortcuts -l [-a]\n"
                        "       shortcuts -r [-k hotkey]\n"
                        "       shortcuts -x\n");
        return 2;
    }
    if (list)
        return sc_list(all);
    if (resident) {
        sc_app app(key);
        return app.run("neobox shortcuts");
    }
    if (sc_show(FALSE) == NULL) {
        fprintf(stderr, "shortcuts: cannot open the window\n");
        return 1;
    }
    nb_message_loop();
    return 0;
}
