/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * accent.cpp - The "accent" applet. Types letters with accents, as
 * Quick Accent of PowerToys does.
 *
 * Usage: accent [-k space|left|right]
 *        accent -l
 *        accent -x
 *
 * The applet stays in the notification area. Hold a letter key and
 * push SPACE (or the key of -k): a bar shows the letters with accents.
 * Each push selects the next one; SHIFT+SPACE selects the one before.
 * Release the letter key to type the selected letter. ESC closes the
 * bar. "accent -l" shows the letters as Unicode code points.
 *
 * The applet types with KEYEVENTF_UNICODE: Windows 2000 or later.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbhook.h"
#include "../lib/nbresident.h"
#include "../lib/nbutil.h"

#define AC_CLASS "neobox.accent.bar"
#define AC_CELL 40 /* The width and height of one letter on the bar. */

/* The letters with accents of one key. */
struct ac_row {
    char key;              /* The letter key, in upper case. */
    const WCHAR *lower;    /* The small letters. */
    const WCHAR *upper;    /* The capital letters, in the same order. */
};

/* The accent table. */
static const struct ac_row ac_rows[] = {
    {'A', L"\x00E0\x00E1\x00E2\x00E3\x00E4\x00E5\x00E6\x0101\x0103\x0105",
          L"\x00C0\x00C1\x00C2\x00C3\x00C4\x00C5\x00C6\x0100\x0102\x0104"},
    {'C', L"\x00E7\x0107\x010D\x0109\x010B", L"\x00C7\x0106\x010C\x0108\x010A"},
    {'D', L"\x010F\x0111\x00F0", L"\x010E\x0110\x00D0"},
    {'E', L"\x00E8\x00E9\x00EA\x00EB\x0113\x0117\x0119\x011B\x20AC",
          L"\x00C8\x00C9\x00CA\x00CB\x0112\x0116\x0118\x011A\x20AC"},
    {'G', L"\x011F\x0123\x011D", L"\x011E\x0122\x011C"},
    {'I', L"\x00EC\x00ED\x00EE\x00EF\x012B\x012F\x0131", L"\x00CC\x00CD\x00CE\x00CF\x012A\x012E\x0130"},
    {'L', L"\x0142\x013E\x013A", L"\x0141\x013D\x0139"},
    {'N', L"\x00F1\x0144\x0148\x0146", L"\x00D1\x0143\x0147\x0145"},
    {'O', L"\x00F2\x00F3\x00F4\x00F5\x00F6\x00F8\x014D\x0151\x0153",
          L"\x00D2\x00D3\x00D4\x00D5\x00D6\x00D8\x014C\x0150\x0152"},
    {'R', L"\x0159\x0155", L"\x0158\x0154"},
    {'S', L"\x00DF\x015B\x0161\x015F\x0219", L"\x1E9E\x015A\x0160\x015E\x0218"},
    {'T', L"\x0165\x0163\x021B\x00FE", L"\x0164\x0162\x021A\x00DE"},
    {'U', L"\x00F9\x00FA\x00FB\x00FC\x016B\x016F\x0171\x0173",
          L"\x00D9\x00DA\x00DB\x00DC\x016A\x016E\x0170\x0172"},
    {'Y', L"\x00FD\x00FF", L"\x00DD\x0178"},
    {'Z', L"\x017A\x017C\x017E", L"\x0179\x017B\x017D"},
    {'0', L"\x2070\x2080\x00B0", L"\x2070\x2080\x00B0"},
    {'1', L"\x00B9\x2081\x00BD\x00BC", L"\x00B9\x2081\x00BD\x00BC"},
    {'2', L"\x00B2\x2082", L"\x00B2\x2082"},
    {'3', L"\x00B3\x2083\x00BE", L"\x00B3\x2083\x00BE"},
};

/*
 * Returns the row of the letter key vk, or NULL.
 */
static const struct ac_row *ac_find(UINT vk)
{
    size_t i;

    for (i = 0; i < sizeof ac_rows / sizeof ac_rows[0]; i++)
        if ((UINT)ac_rows[i].key == vk)
            return &ac_rows[i];
    return NULL;
}

/* The accent applet: a resident applet, a hook listener and the bar. */
class ac_app final : public nb_resident, public nb_input_listener {
public:
    /*
     * Makes the applet for the select key vk.
     */
    explicit ac_app(UINT vk)
        : nb_resident("accent"), nb_input_listener(NB_HOOK_KEYBOARD), select_vk(vk)
    {
    }

protected:
    /*
     * Makes the bar window and starts the keyboard hook.
     */
    BOOL on_start(void) override;

    /*
     * Removes the bar window.
     */
    void on_stop(void) override;

    /*
     * Follows the letter key and the select key.
     */
    BOOL on_input(const nb_input_event &e) override;

private:
    /*
     * Window procedure of the bar.
     */
    static LRESULT CALLBACK bar_proc(HWND wnd, UINT msg, WPARAM wp, LPARAM lp);

    /*
     * Shows the bar at the active window, with the selection.
     */
    void show_bar(void);

    /*
     * Paints the bar.
     */
    void paint(HDC dc);

    UINT select_vk;                /* The key that selects. */
    const struct ac_row *row = NULL; /* The row of the held letter, or NULL. */
    UINT held = 0;                 /* The held letter key, or 0. */
    BOOL capital = FALSE;          /* SHIFT was down at the letter push. */
    int pos = -1;                  /* The selected letter, or -1. */
    HWND bar = NULL;               /* The bar window. */
    static ac_app *self;           /* The object for the bar procedure. */
};

ac_app *ac_app::self;

/*
 * Makes the bar window and starts the keyboard hook.
 */
BOOL ac_app::on_start(void)
{
    WNDCLASSA wc;

    if (!nb_nt_at_least(5, 0)) {
        fprintf(stderr, "accent: typing Unicode letters needs Windows 2000 or later\n");
        return FALSE;
    }
    self = this;
    memset(&wc, 0, sizeof wc);
    wc.lpfnWndProc = bar_proc;
    wc.hInstance = GetModuleHandleA(NULL);
    wc.hbrBackground = (HBRUSH)GetStockObject(WHITE_BRUSH);
    wc.lpszClassName = AC_CLASS;
    RegisterClassA(&wc);
    bar = CreateWindowExA(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, AC_CLASS, "",
                          WS_POPUP | WS_BORDER, 0, 0, 0, 0, NULL, NULL, wc.hInstance, NULL);
    nb_hook_add(this);
    if (bar == NULL || !nb_hook_start(wnd_)) {
        fprintf(stderr, "accent: Windows has no low-level keyboard hook\n");
        return FALSE;
    }
    return TRUE;
}

/*
 * Removes the bar window.
 */
void ac_app::on_stop(void)
{
    if (bar != NULL)
        DestroyWindow(bar);
    bar = NULL;
}

/*
 * Paints the bar.
 */
void ac_app::paint(HDC dc)
{
    const WCHAR *letters;
    HFONT font, old;
    int i, n;

    if (row == NULL)
        return;
    letters = capital ? row->upper : row->lower;
    n = lstrlenW(letters);
    font = CreateFontA(AC_CELL * 2 / 3, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0,
                       5 /* CLEARTYPE_QUALITY */, 0, "Segoe UI");
    old = (HFONT)SelectObject(dc, font);
    SetBkMode(dc, TRANSPARENT);
    for (i = 0; i < n; i++) {
        RECT r = {i * AC_CELL, 0, (i + 1) * AC_CELL, AC_CELL};
        if (i == pos) {
            HBRUSH b = CreateSolidBrush(RGB(0, 120, 215));
            FillRect(dc, &r, b);
            DeleteObject(b);
            SetTextColor(dc, RGB(255, 255, 255));
        } else {
            SetTextColor(dc, RGB(0, 0, 0));
        }
        /* TextOutW and GetTextExtentPoint32W exist on all Windows versions. */
        {
            SIZE sz;
            GetTextExtentPoint32W(dc, letters + i, 1, &sz);
            TextOutW(dc, r.left + (AC_CELL - sz.cx) / 2, (AC_CELL - sz.cy) / 2, letters + i, 1);
        }
    }
    SelectObject(dc, old);
    DeleteObject(font);
}

/*
 * Window procedure of the bar.
 */
LRESULT CALLBACK ac_app::bar_proc(HWND wnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_PAINT && self != NULL) {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(wnd, &ps);
        self->paint(dc);
        EndPaint(wnd, &ps);
        return 0;
    }
    if (msg == WM_MOUSEACTIVATE)
        return MA_NOACTIVATE;
    return DefWindowProcA(wnd, msg, wp, lp);
}

/*
 * Shows the bar at the active window, with the selection.
 */
void ac_app::show_bar(void)
{
    int n = lstrlenW(capital ? row->upper : row->lower), w = n * AC_CELL + 2;
    HWND fg = GetForegroundWindow();
    RECT r;
    POINT caret;

    /* Put the bar below the text cursor of the active window if it is known. */
    if (fg != NULL && GetWindowRect(fg, &r)) {
        caret.x = (r.left + r.right - w) / 2;
        caret.y = r.top + 60;
    } else {
        caret.x = (GetSystemMetrics(SM_CXSCREEN) - w) / 2;
        caret.y = 60;
    }
    SetWindowPos(bar, HWND_TOPMOST, caret.x, caret.y, w, AC_CELL + 2,
                 SWP_NOACTIVATE | SWP_SHOWWINDOW);
    InvalidateRect(bar, NULL, TRUE);
}

/*
 * Follows the letter key and the select key.
 */
BOOL ac_app::on_input(const nb_input_event &e)
{
    BOOL down = e.msg == WM_KEYDOWN || e.msg == WM_SYSKEYDOWN;

    if (e.own)
        return FALSE;
    if (held == 0) {
        /* A letter push without CTRL, ALT or Win starts to follow the letter. */
        if (down && ac_find(e.vk) != NULL && !(GetAsyncKeyState(VK_CONTROL) & 0x8000) &&
            !(GetAsyncKeyState(VK_MENU) & 0x8000) && !(GetAsyncKeyState(VK_LWIN) & 0x8000)) {
            held = e.vk;
            row = ac_find(e.vk);
            capital = ((GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0) !=
                      ((GetKeyState(VK_CAPITAL) & 1) != 0);
            pos = -1;
        }
        return FALSE;
    }
    if (e.vk == held) {
        if (down)
            return pos >= 0; /* The auto-repeat of the held letter stops while the bar shows. */
        /* The letter goes up: type the selected letter in place of the first one. */
        if (pos >= 0) {
            const WCHAR *letters = capital ? row->upper : row->lower;
            ShowWindow(bar, SW_HIDE);
            nb_send_key(VK_BACK, FALSE);
            nb_send_key(VK_BACK, TRUE);
            nb_send_unicode(letters[pos]);
        }
        held = 0;
        row = NULL;
        pos = -1;
        return FALSE;
    }
    if (e.vk == select_vk || (pos >= 0 && (e.vk == VK_LEFT || e.vk == VK_RIGHT))) {
        int n = lstrlenW(capital ? row->upper : row->lower);
        if (down) {
            BOOL back = e.vk == VK_LEFT || (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;
            pos = pos < 0 ? (back ? n - 1 : 0) : (pos + (back ? n - 1 : 1)) % n;
            show_bar();
        }
        return TRUE;
    }
    if (pos >= 0 && e.vk == VK_ESCAPE) {
        if (down) {
            ShowWindow(bar, SW_HIDE);
            pos = -1;
        }
        return TRUE;
    }
    if (pos >= 0 && (e.vk == VK_SHIFT || e.vk == VK_LSHIFT || e.vk == VK_RSHIFT))
        return FALSE;
    /* Another key: stop following the letter. */
    if (down && pos < 0) {
        held = 0;
        row = NULL;
    }
    return FALSE;
}

/*
 * Shows the accent table as Unicode code points.
 */
static int ac_list(void)
{
    size_t i;
    int k;

    for (i = 0; i < sizeof ac_rows / sizeof ac_rows[0]; i++) {
        printf("%c ", ac_rows[i].key);
        for (k = 0; ac_rows[i].lower[k] != 0; k++)
            printf(" U+%04X", (unsigned)ac_rows[i].lower[k]);
        printf("\n");
    }
    return 0;
}

/*
 * Entry function of the "accent" applet.
 */
int nb_applet_accent(int argc, char **argv)
{
    struct nb_getopt go;
    UINT vk = VK_SPACE;
    int c;

    if (argc == 2 && strcmp(argv[1], "-x") == 0)
        return nb_resident::stop("accent");
    if (argc == 2 && strcmp(argv[1], "-l") == 0)
        return ac_list();
    memset(&go, 0, sizeof go);
    while ((c = nb_getopt(argc, argv, "k:", &go)) != -1) {
        if (c == 'k' && _stricmp(go.arg, "space") == 0)
            vk = VK_SPACE;
        else if (c == 'k' && _stricmp(go.arg, "left") == 0)
            vk = VK_LEFT;
        else if (c == 'k' && _stricmp(go.arg, "right") == 0)
            vk = VK_RIGHT;
        else
            go.index = argc + 1;
    }
    if (go.index != argc) {
        fprintf(stderr, "Usage: accent [-k space|left|right]\n"
                        "       accent -l\n"
                        "       accent -x\n");
        return 2;
    }
    ac_app app(vk);
    return app.run("neobox accent (hold a letter, push SPACE)");
}
