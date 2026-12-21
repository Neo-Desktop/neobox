/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * wincmd.cpp - The "wincmd" applet. Does small Windows tasks from the
 * command line: monitor, volume, windows, keys, CD tray, display mode,
 * power and registry.
 *
 * The functions are a part of those of NirCmd.
 *
 * Usage: wincmd command [arguments]
 *        wincmd script file
 *        wincmd list
 *
 * "wincmd list" shows the commands. "wincmd script" runs one command
 * from each line of a file. A line that starts with "#" is a comment.
 * Most commands need Windows 98 or NT 4.0 and later. Each command
 * loads the functions that it needs at run time.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbhotkey.h"
#include "../lib/nbresident.h"
#include "../lib/nbutil.h"
#include "../lib/nbwinpos.h"

#define WC_MAX_ARGS 16

/* One command: its name, the number of arguments, the function and help. */
struct wc_command {
    const char *name;
    int min_args, max_args;
    int (*fn)(int argc, char **argv);
    const char *usage;
};

/* Data of a search for a window by its title. */
struct wc_find {
    const char *text;
    HWND found;
};

/*
 * Returns the virtual key code of a key name ("enter", "f5", "a",
 * "0x41" and so on). Returns 0 if the name is not known. The names of
 * nbhotkey.h apply, and some short and media key names.
 */
static BYTE wc_key(const char *name)
{
    static const struct {
        const char *name;
        BYTE vk;
    } keys[] = {
        {"back", VK_BACK},     {"pgdn", VK_NEXT},      {"shift", VK_SHIFT},
        {"ctrl", VK_CONTROL},  {"alt", VK_MENU},       {"mute", 0xAD},
        {"volumedown", 0xAE},  {"volumeup", 0xAF},     {"next", 0xB0},
        {"prev", 0xB1},        {"stop", 0xB2},         {"playpause", 0xB3},
    };
    size_t i;

    for (i = 0; i < sizeof keys / sizeof keys[0]; i++)
        if (lstrcmpiA(keys[i].name, name) == 0)
            return keys[i].vk;
    return (BYTE)nb_key_from_name(name);
}

/*
 * Presses and releases a key "times" times.
 */
static void wc_tap(BYTE vk, int times)
{
    int i;
    for (i = 0; i < times; i++) {
        keybd_event(vk, 0, 0, 0);
        keybd_event(vk, 0, KEYEVENTF_KEYUP, 0);
    }
}

/*
 * EnumWindows function: keeps the first visible top-level window whose
 * title contains the text.
 */
static BOOL CALLBACK wc_find_fn(HWND w, LPARAM lp)
{
    struct wc_find *f = (struct wc_find *)lp;
    char title[512];

    if (!IsWindowVisible(w) || GetWindowTextA(w, title, sizeof title) == 0)
        return TRUE;
    if (nb_contains(title, f->text)) {
        f->found = w;
        return FALSE;
    }
    return TRUE;
}

/*
 * Finds a window: "foreground" is the active window, "0x..." is a
 * window handle, other text is a part of the title. Returns NULL and
 * writes an error if no window agrees.
 */
static HWND wc_window(const char *spec)
{
    struct wc_find f;

    if (lstrcmpiA(spec, "foreground") == 0)
        return GetForegroundWindow();
    if (spec[0] == '0' && (spec[1] == 'x' || spec[1] == 'X'))
        return (HWND)(ULONG_PTR)strtoul(spec, NULL, 16);
    f.text = spec;
    f.found = NULL;
    EnumWindows(wc_find_fn, (LPARAM)&f);
    if (f.found == NULL)
        fprintf(stderr, "wincmd: no window has \"%s\" in its title\n", spec);
    return f.found;
}

/*
 * monitor off|on|lowpower: Changes the power state of the monitors.
 */
static int wc_monitor(int argc, char **argv)
{
    LPARAM state;

    (void)argc;
    if (lstrcmpiA(argv[1], "off") == 0)
        state = 2;
    else if (lstrcmpiA(argv[1], "lowpower") == 0)
        state = 1;
    else if (lstrcmpiA(argv[1], "on") == 0)
        state = -1;
    else
        return 2;
    SendMessageTimeoutA(HWND_BROADCAST, WM_SYSCOMMAND, SC_MONITORPOWER, state, SMTO_ABORTIFHUNG,
                        2000, NULL);
    if (state == -1)
        mouse_event(MOUSEEVENTF_MOVE, 0, 1, 0, 0);
    return 0;
}

/*
 * screensaver: Starts the screen saver.
 */
static int wc_screensaver(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    PostMessageA(GetDesktopWindow(), WM_SYSCOMMAND, SC_SCREENSAVE, 0);
    return 0;
}

/*
 * mutesysvolume | changesysvolume +-steps: Uses the volume keys, so it
 * operates with each mixer and each version of Windows that has them.
 */
static int wc_volume(int argc, char **argv)
{
    int steps;

    if (lstrcmpiA(argv[0], "mutesysvolume") == 0) {
        wc_tap(0xAD, 1);
        return 0;
    }
    if (argc < 2)
        return 2;
    steps = atoi(argv[1]);
    if (steps == 0)
        return 2;
    wc_tap(steps > 0 ? 0xAF : 0xAE, abs(steps));
    return 0;
}

/*
 * sendkey key [press|down|up]: Sends a key to the active window.
 */
static int wc_sendkey(int argc, char **argv)
{
    BYTE vk = wc_key(argv[1]);
    const char *how = argc > 2 ? argv[2] : "press";

    if (vk == 0) {
        fprintf(stderr, "wincmd: unknown key '%s'\n", argv[1]);
        return 2;
    }
    if (lstrcmpiA(how, "down") == 0)
        keybd_event(vk, 0, 0, 0);
    else if (lstrcmpiA(how, "up") == 0)
        keybd_event(vk, 0, KEYEVENTF_KEYUP, 0);
    else if (lstrcmpiA(how, "press") == 0)
        wc_tap(vk, 1);
    else
        return 2;
    return 0;
}

/*
 * setcursor x y: Moves the mouse pointer.
 */
static int wc_setcursor(int argc, char **argv)
{
    (void)argc;
    return SetCursorPos(atoi(argv[1]), atoi(argv[2])) ? 0 : 1;
}

/*
 * win action window [value]: Closes, hides, shows, moves to the front,
 * or changes the transparency of a window.
 */
static int wc_win(int argc, char **argv)
{
    typedef BOOL(WINAPI * alpha_fn)(HWND, COLORREF, BYTE, DWORD);
    const char *act = argv[1];
    HWND w = wc_window(argv[2]);

    if (w == NULL)
        return 1;
    if (lstrcmpiA(act, "close") == 0)
        PostMessageA(w, WM_CLOSE, 0, 0);
    else if (lstrcmpiA(act, "min") == 0)
        ShowWindow(w, SW_MINIMIZE);
    else if (lstrcmpiA(act, "max") == 0)
        ShowWindow(w, SW_MAXIMIZE);
    else if (lstrcmpiA(act, "normal") == 0)
        ShowWindow(w, SW_RESTORE);
    else if (lstrcmpiA(act, "hide") == 0)
        ShowWindow(w, SW_HIDE);
    else if (lstrcmpiA(act, "show") == 0)
        ShowWindow(w, SW_SHOW);
    else if (lstrcmpiA(act, "activate") == 0)
        SetForegroundWindow(w);
    else if (lstrcmpiA(act, "settopmost") == 0)
        SetWindowPos(w, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
    else if (lstrcmpiA(act, "unsettopmost") == 0)
        SetWindowPos(w, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
    else if (lstrcmpiA(act, "trans") == 0 && argc > 3) {
        alpha_fn alpha = (alpha_fn)(void *)nb_proc("user32.dll", "SetLayeredWindowAttributes");
        if (alpha == NULL) {
            fprintf(stderr, "wincmd: transparency needs Windows 2000 or later\n");
            return 1;
        }
        SetWindowLongA(w, GWL_EXSTYLE, GetWindowLongA(w, GWL_EXSTYLE) | 0x80000 /* LAYERED */);
        alpha(w, 0, (BYTE)atoi(argv[3]), 2 /* LWA_ALPHA */);
    } else
        return 2;
    return 0;
}

/*
 * cdrom open|close [drive:]: Opens or closes the tray of a CD drive
 * through MCI.
 */
static int wc_cdrom(int argc, char **argv)
{
    typedef DWORD(WINAPI * mci_fn)(LPCSTR, LPSTR, UINT, HWND);
    mci_fn mci = (mci_fn)(void *)nb_proc("winmm.dll", "mciSendStringA");
    char cmd[128];
    BOOL open = lstrcmpiA(argv[1], "open") == 0;

    if (!open && lstrcmpiA(argv[1], "close") != 0)
        return 2;
    if (mci == NULL) {
        fprintf(stderr, "wincmd: this Windows has no MCI\n");
        return 1;
    }
    if (argc > 2)
        _snprintf(cmd, sizeof cmd, "open %c: type cdaudio alias nbcd", argv[2][0]);
    else
        lstrcpyA(cmd, "open cdaudio alias nbcd");
    cmd[sizeof cmd - 1] = '\0';
    if (mci(cmd, NULL, 0, NULL) != 0) {
        fprintf(stderr, "wincmd: cannot open the CD drive\n");
        return 1;
    }
    mci(open ? "set nbcd door open" : "set nbcd door closed", NULL, 0, NULL);
    mci("close nbcd", NULL, 0, NULL);
    return 0;
}

/*
 * emptybin [drive:]: Empties the recycle bin with no questions.
 */
static int wc_emptybin(int argc, char **argv)
{
    typedef HRESULT(WINAPI * empty_fn)(HWND, LPCSTR, DWORD);
    empty_fn empty = (empty_fn)(void *)nb_proc("shell32.dll", "SHEmptyRecycleBinA");
    HRESULT hr;

    if (empty == NULL) {
        fprintf(stderr, "wincmd: this Windows cannot empty the recycle bin (needs IE 4)\n");
        return 1;
    }
    /* SHERB_NOCONFIRMATION | SHERB_NOPROGRESSUI | SHERB_NOSOUND */
    hr = empty(NULL, argc > 1 ? argv[1] : NULL, 0x7);
    return SUCCEEDED(hr) || hr == (HRESULT)0x8000FFFF /* already empty */ ? 0 : 1;
}

/*
 * setdisplay width height bits [hz]: Changes the display mode of the
 * primary monitor and keeps it in the registry.
 */
static int wc_setdisplay(int argc, char **argv)
{
    DEVMODEA dm;
    LONG rc;

    memset(&dm, 0, sizeof dm);
    dm.dmSize = sizeof dm;
    dm.dmPelsWidth = (DWORD)atoi(argv[1]);
    dm.dmPelsHeight = (DWORD)atoi(argv[2]);
    dm.dmBitsPerPel = (DWORD)atoi(argv[3]);
    dm.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_BITSPERPEL;
    if (argc > 4) {
        dm.dmDisplayFrequency = (DWORD)atoi(argv[4]);
        dm.dmFields |= DM_DISPLAYFREQUENCY;
    }
    rc = ChangeDisplaySettingsA(&dm, CDS_UPDATEREGISTRY);
    if (rc != DISP_CHANGE_SUCCESSFUL) {
        fprintf(stderr, "wincmd: the display does not accept this mode (%ld)\n", (long)rc);
        return 1;
    }
    return 0;
}

/*
 * standby | hibernate | lockws: Puts the computer to sleep, hibernates
 * it, or locks the workstation.
 */
static int wc_power(int argc, char **argv)
{
    typedef BOOLEAN(WINAPI * suspend_fn)(BOOLEAN, BOOLEAN, BOOLEAN);
    typedef BOOL(WINAPI * lock_fn)(void);

    (void)argc;
    if (lstrcmpiA(argv[0], "lockws") == 0) {
        lock_fn lock = (lock_fn)(void *)nb_proc("user32.dll", "LockWorkStation");
        if (lock == NULL) {
            fprintf(stderr, "wincmd: lockws needs Windows 2000 or later\n");
            return 1;
        }
        return lock() ? 0 : 1;
    }
    nb_enable_privilege("SeShutdownPrivilege");
    if (nb_nt_at_least(5, 0)) {
        suspend_fn suspend = (suspend_fn)(void *)nb_proc("powrprof.dll", "SetSuspendState");
        if (suspend != NULL)
            return suspend(lstrcmpiA(argv[0], "hibernate") == 0, FALSE, FALSE) ? 0 : 1;
    }
    return SetSystemPowerState(lstrcmpiA(argv[0], "standby") == 0, FALSE) ? 0 : 1;
}

/*
 * exitwin logoff|reboot|poweroff|shutdown [force]: Ends the session or
 * stops the computer.
 */
static int wc_exitwin(int argc, char **argv)
{
    UINT flags;

    if (lstrcmpiA(argv[1], "logoff") == 0)
        flags = EWX_LOGOFF;
    else if (lstrcmpiA(argv[1], "reboot") == 0)
        flags = EWX_REBOOT;
    else if (lstrcmpiA(argv[1], "poweroff") == 0)
        flags = EWX_POWEROFF;
    else if (lstrcmpiA(argv[1], "shutdown") == 0)
        flags = EWX_SHUTDOWN;
    else
        return 2;
    if (argc > 2 && lstrcmpiA(argv[2], "force") == 0)
        flags |= EWX_FORCE;
    nb_enable_privilege("SeShutdownPrivilege");
    if (!ExitWindowsEx(flags, 0)) {
        nb_win_error("wincmd", "cannot end the session", GetLastError());
        return 1;
    }
    return 0;
}

/*
 * Splits "HKCU\Software\x" into a root key and a subkey. Returns NULL
 * if the root is not known.
 */
static HKEY wc_root(const char *path, const char **subkey)
{
    static const struct {
        const char *name;
        HKEY key;
    } roots[] = {
        {"HKLM", HKEY_LOCAL_MACHINE}, {"HKEY_LOCAL_MACHINE", HKEY_LOCAL_MACHINE},
        {"HKCU", HKEY_CURRENT_USER},  {"HKEY_CURRENT_USER", HKEY_CURRENT_USER},
        {"HKCR", HKEY_CLASSES_ROOT},  {"HKEY_CLASSES_ROOT", HKEY_CLASSES_ROOT},
        {"HKU", HKEY_USERS},          {"HKEY_USERS", HKEY_USERS},
    };
    const char *slash = strchr(path, '\\');
    size_t n = slash != NULL ? (size_t)(slash - path) : strlen(path);
    size_t i;

    *subkey = slash != NULL ? slash + 1 : "";
    for (i = 0; i < sizeof roots / sizeof roots[0]; i++)
        if (strlen(roots[i].name) == n && _strnicmp(roots[i].name, path, n) == 0)
            return roots[i].key;
    return NULL;
}

/*
 * regsetval sz|expand_sz|dword key value data, or regdelval key value:
 * Writes or deletes a registry value.
 */
static int wc_reg(int argc, char **argv)
{
    BOOL del = lstrcmpiA(argv[0], "regdelval") == 0;
    const char *sub;
    HKEY root, k;
    LONG rc;

    root = wc_root(argv[del ? 1 : 2], &sub);
    if (root == NULL || (!del && argc < 5)) {
        fprintf(stderr, "wincmd: give a key such as HKCU\\Software\\Name\n");
        return 2;
    }
    if (del) {
        rc = RegOpenKeyExA(root, sub, 0, KEY_SET_VALUE, &k);
        if (rc == ERROR_SUCCESS) {
            rc = RegDeleteValueA(k, argv[2]);
            RegCloseKey(k);
        }
    } else {
        rc = RegCreateKeyExA(root, sub, 0, NULL, 0, KEY_SET_VALUE, NULL, &k, NULL);
        if (rc == ERROR_SUCCESS) {
            if (lstrcmpiA(argv[1], "dword") == 0) {
                DWORD v = strtoul(argv[4], NULL, 0);
                rc = RegSetValueExA(k, argv[3], 0, REG_DWORD, (const BYTE *)&v, sizeof v);
            } else if (lstrcmpiA(argv[1], "sz") == 0 || lstrcmpiA(argv[1], "expand_sz") == 0) {
                DWORD type = lstrcmpiA(argv[1], "sz") == 0 ? REG_SZ : REG_EXPAND_SZ;
                rc = RegSetValueExA(k, argv[3], 0, type, (const BYTE *)argv[4],
                                    (DWORD)strlen(argv[4]) + 1);
            } else
                rc = ERROR_INVALID_PARAMETER;
            RegCloseKey(k);
        }
    }
    if (rc != ERROR_SUCCESS) {
        nb_win_error("wincmd", del ? "cannot delete the value" : "cannot write the value",
                     (DWORD)rc);
        return 1;
    }
    return 0;
}

/*
 * infobox text [title]: Shows a message box.
 */
static int wc_infobox(int argc, char **argv)
{
    MessageBoxA(NULL, argv[1], argc > 2 ? argv[2] : "neobox", MB_OK | MB_ICONINFORMATION);
    return 0;
}

/*
 * beep [frequency milliseconds]: Makes a sound.
 */
static int wc_beep(int argc, char **argv)
{
    if (argc > 2 && !nb_is_win9x())
        return Beep((DWORD)atoi(argv[1]), (DWORD)atoi(argv[2])) ? 0 : 1;
    MessageBeep(0xFFFFFFFF);
    return 0;
}

/*
 * wait milliseconds: Waits.
 */
static int wc_wait(int argc, char **argv)
{
    (void)argc;
    Sleep((DWORD)atoi(argv[1]));
    return 0;
}

/*
 * echo text...: Writes the text. A script can use it to show progress.
 */
static int wc_echo(int argc, char **argv)
{
    int i;
    for (i = 1; i < argc; i++)
        printf("%s%s", argv[i], i + 1 < argc ? " " : "");
    putchar('\n');
    return 0;
}

#define WC_ONTOP_MAX 16      /* The largest number of pinned windows. */
#define WC_ONTOP_HOTKEY 1    /* The hot key ID of "ontop -k". */
#define WC_ONTOP_TIMER 1     /* The timer that moves the borders. */
#define WC_ONTOP_BORDER 4    /* The border width in pixels. */
#define WC_ONTOP_CLASS "neobox.wincmd.ontop.border"

/*
 * Window procedure of a border window: paints it in the border color.
 */
static LRESULT CALLBACK wc_border_proc(HWND wnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_NCHITTEST)
        return HTTRANSPARENT;
    return DefWindowProcA(wnd, msg, wp, lp);
}

/* The resident "wincmd ontop -k" applet: pins windows with a hot key. */
class wc_ontop final : public nb_resident {
public:
    /*
     * Makes the applet for the hot key text key.
     */
    explicit wc_ontop(const char *key) : nb_resident("wincmd.ontop"), hotkey(key) {}

protected:
    /*
     * Registers the hot key, the border class and the timer.
     */
    BOOL on_start(void) override;

    /*
     * Unpins all windows and removes the borders.
     */
    void on_stop(void) override;

    /*
     * Pins or unpins the active window.
     */
    void on_hotkey(int id) override;

    /*
     * Moves each border to its window, and forgets closed windows.
     */
    void on_timer(UINT_PTR id) override;

private:
    /*
     * Removes pinned window i from the list. unpin also makes it a
     * normal window again.
     */
    void drop(int i, BOOL unpin);

    const char *hotkey;              /* The hot key text. */
    int n = 0;                       /* The number of pinned windows. */
    HWND pinned[WC_ONTOP_MAX] = {};  /* The pinned windows. */
    HWND border[WC_ONTOP_MAX] = {};  /* Their border windows. */
    RECT at[WC_ONTOP_MAX] = {};      /* The frame of each border now. */
};

/*
 * Registers the hot key, the border class and the timer.
 */
BOOL wc_ontop::on_start(void)
{
    WNDCLASSA wc;

    if (!nb_hotkey_register(wnd_, WC_ONTOP_HOTKEY, hotkey, "wincmd"))
        return FALSE;
    memset(&wc, 0, sizeof wc);
    wc.lpfnWndProc = wc_border_proc;
    wc.hInstance = GetModuleHandleA(NULL);
    wc.hbrBackground = CreateSolidBrush(RGB(0, 120, 215));
    wc.lpszClassName = WC_ONTOP_CLASS;
    RegisterClassA(&wc);
    SetTimer(wnd_, WC_ONTOP_TIMER, 100, NULL);
    return TRUE;
}

/*
 * Removes pinned window i from the list. unpin also makes it a normal
 * window again.
 */
void wc_ontop::drop(int i, BOOL unpin)
{
    if (unpin && IsWindow(pinned[i]))
        SetWindowPos(pinned[i], HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    DestroyWindow(border[i]);
    n--;
    pinned[i] = pinned[n];
    border[i] = border[n];
    at[i] = at[n];
}

/*
 * Unpins all windows and removes the borders.
 */
void wc_ontop::on_stop(void)
{
    while (n > 0)
        drop(n - 1, TRUE);
}

/*
 * Pins or unpins the active window.
 */
void wc_ontop::on_hotkey(int id)
{
    HWND w = GetForegroundWindow();
    int i;

    if (id != WC_ONTOP_HOTKEY || w == NULL || !nb_is_app_window(w))
        return;
    for (i = 0; i < n; i++)
        if (pinned[i] == w) {
            drop(i, TRUE);
            return;
        }
    if (n >= WC_ONTOP_MAX) {
        MessageBeep(MB_ICONEXCLAMATION);
        return;
    }
    SetWindowPos(w, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
    pinned[n] = w;
    border[n] = CreateWindowExA(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_TRANSPARENT |
                                    WS_EX_NOACTIVATE,
                                WC_ONTOP_CLASS, "", WS_POPUP, 0, 0, 0, 0, NULL, NULL,
                                GetModuleHandleA(NULL), NULL);
    SetRectEmpty(&at[n]);
    n++;
    on_timer(WC_ONTOP_TIMER);
}

/*
 * Moves each border to its window, and forgets closed windows.
 */
void wc_ontop::on_timer(UINT_PTR id)
{
    int i;

    if (id != WC_ONTOP_TIMER)
        return;
    for (i = n - 1; i >= 0; i--) {
        RECT f, o;
        HRGN outer, inner;
        if (!IsWindow(pinned[i])) {
            drop(i, FALSE);
            continue;
        }
        if (IsIconic(pinned[i]) || !IsWindowVisible(pinned[i])) {
            ShowWindow(border[i], SW_HIDE);
            continue;
        }
        nb_window_frame(pinned[i], &f);
        if (EqualRect(&f, &at[i]) && IsWindowVisible(border[i]))
            continue;
        at[i] = f;
        o = f;
        InflateRect(&o, WC_ONTOP_BORDER, WC_ONTOP_BORDER);
        /* A frame-shaped region: the outer rectangle without the window. */
        outer = CreateRectRgn(0, 0, o.right - o.left, o.bottom - o.top);
        inner = CreateRectRgn(WC_ONTOP_BORDER, WC_ONTOP_BORDER, o.right - o.left - WC_ONTOP_BORDER,
                              o.bottom - o.top - WC_ONTOP_BORDER);
        CombineRgn(outer, outer, inner, RGN_DIFF);
        DeleteObject(inner);
        SetWindowPos(border[i], HWND_TOPMOST, o.left, o.top, o.right - o.left, o.bottom - o.top,
                     SWP_NOACTIVATE | SWP_SHOWWINDOW);
        SetWindowRgn(border[i], outer, TRUE);
    }
}

/*
 * ontop window | -k [hotkey] | -x: Pins a window on top of the others
 * and unpins it the next time. With -k, stays in the notification area:
 * the hot key (Win+Ctrl+T) pins or unpins the active window, which gets
 * a colored border. -x stops that copy.
 */
static int wc_ontop_cmd(int argc, char **argv)
{
    HWND w;

    if (strcmp(argv[1], "-x") == 0)
        return argc == 2 ? nb_resident::stop("wincmd.ontop") : 2;
    if (strcmp(argv[1], "-k") == 0) {
        wc_ontop app(argc > 2 ? argv[2] : "Win+Ctrl+T");
        return app.run("neobox always on top");
    }
    if (argc != 2)
        return 2;
    w = wc_window(argv[1]);
    if (w == NULL)
        return 1;
    SetWindowPos(w, (GetWindowLongA(w, GWL_EXSTYLE) & WS_EX_TOPMOST) ? HWND_NOTOPMOST : HWND_TOPMOST,
                 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
    return 0;
}

static int wc_list(int argc, char **argv);
static int wc_script(int argc, char **argv);

/* The commands, in the order that "wincmd list" shows them. */
static const struct wc_command wc_commands[] = {
    {"beep", 0, 2, wc_beep, "beep [frequency ms]"},
    {"cdrom", 1, 2, wc_cdrom, "cdrom open|close [drive:]"},
    {"changesysvolume", 1, 1, wc_volume, "changesysvolume +steps|-steps"},
    {"echo", 0, WC_MAX_ARGS, wc_echo, "echo text"},
    {"emptybin", 0, 1, wc_emptybin, "emptybin [drive:]"},
    {"exitwin", 1, 2, wc_exitwin, "exitwin logoff|reboot|poweroff|shutdown [force]"},
    {"hibernate", 0, 0, wc_power, "hibernate"},
    {"infobox", 1, 2, wc_infobox, "infobox text [title]"},
    {"list", 0, 0, wc_list, "list"},
    {"lockws", 0, 0, wc_power, "lockws"},
    {"monitor", 1, 1, wc_monitor, "monitor off|on|lowpower"},
    {"mutesysvolume", 0, 0, wc_volume, "mutesysvolume"},
    {"ontop", 1, 2, wc_ontop_cmd, "ontop window | ontop -k [hotkey] | ontop -x"},
    {"regdelval", 2, 2, wc_reg, "regdelval key value"},
    {"regsetval", 4, 4, wc_reg, "regsetval sz|expand_sz|dword key value data"},
    {"screensaver", 0, 0, wc_screensaver, "screensaver"},
    {"script", 1, 1, wc_script, "script file"},
    {"sendkey", 1, 2, wc_sendkey, "sendkey key [press|down|up]"},
    {"setcursor", 2, 2, wc_setcursor, "setcursor x y"},
    {"setdisplay", 3, 4, wc_setdisplay, "setdisplay width height bits [hz]"},
    {"standby", 0, 0, wc_power, "standby"},
    {"wait", 1, 1, wc_wait, "wait milliseconds"},
    {"win", 2, 3, wc_win,
     "win close|min|max|normal|hide|show|activate|settopmost|unsettopmost|trans window [alpha]"},
};

/*
 * list: Writes the commands and their arguments.
 */
static int wc_list(int argc, char **argv)
{
    size_t i;

    (void)argc;
    (void)argv;
    for (i = 0; i < sizeof wc_commands / sizeof wc_commands[0]; i++)
        printf("  %s\n", wc_commands[i].usage);
    printf("A window is \"foreground\", a handle such as 0x1234, or a part of its title.\n");
    return 0;
}

/*
 * Runs one command. Returns its exit code, or 2 if the command or the
 * number of arguments is not correct.
 */
static int wc_run(int argc, char **argv)
{
    size_t i;

    for (i = 0; i < sizeof wc_commands / sizeof wc_commands[0]; i++) {
        const struct wc_command *c = &wc_commands[i];
        int rc;
        if (lstrcmpiA(c->name, argv[0]) != 0)
            continue;
        if (argc - 1 < c->min_args || argc - 1 > c->max_args) {
            fprintf(stderr, "Usage: wincmd %s\n", c->usage);
            return 2;
        }
        rc = c->fn(argc, argv);
        if (rc == 2)
            fprintf(stderr, "Usage: wincmd %s\n", c->usage);
        return rc;
    }
    fprintf(stderr, "wincmd: unknown command '%s' (type \"wincmd list\")\n", argv[0]);
    return 2;
}

/*
 * Splits a line into words. A word in double quotes can contain
 * spaces. Returns the number of words.
 */
static int wc_split(char *line, char **words, int max)
{
    int n = 0;

    while (*line != '\0' && n < max) {
        while (*line == ' ' || *line == '\t')
            line++;
        if (*line == '\0')
            break;
        if (*line == '"') {
            words[n++] = ++line;
            while (*line != '\0' && *line != '"')
                line++;
        } else {
            words[n++] = line;
            while (*line != '\0' && *line != ' ' && *line != '\t')
                line++;
        }
        if (*line != '\0')
            *line++ = '\0';
    }
    return n;
}

/*
 * script file: Runs the commands in a file, one on each line. Stops at
 * the first command that fails.
 */
static int wc_script(int argc, char **argv)
{
    char line[1024];
    unsigned long number = 0;
    FILE *f;

    (void)argc;
    f = fopen(argv[1], "r");
    if (f == NULL) {
        fprintf(stderr, "wincmd: cannot open %s\n", argv[1]);
        return 1;
    }
    while (fgets(line, sizeof line, f) != NULL) {
        char *words[WC_MAX_ARGS];
        int n, rc;
        number++;
        line[strcspn(line, "\r\n")] = '\0';
        n = wc_split(line, words, WC_MAX_ARGS);
        if (n == 0 || words[0][0] == '#')
            continue;
        if (lstrcmpiA(words[0], "script") == 0) {
            fprintf(stderr, "wincmd: %s:%lu: a script cannot run a script\n", argv[1], number);
            fclose(f);
            return 2;
        }
        rc = wc_run(n, words);
        if (rc != 0) {
            fprintf(stderr, "wincmd: %s:%lu: the command failed\n", argv[1], number);
            fclose(f);
            return rc;
        }
    }
    fclose(f);
    return 0;
}

/*
 * Entry function of the "wincmd" applet.
 */
int nb_applet_wincmd(int argc, char **argv)
{
    if (argc < 2 || strcmp(argv[1], "-h") == 0 || strcmp(argv[1], "--help") == 0) {
        fprintf(stderr, "Usage: wincmd command [arguments]\n"
                        "Type \"wincmd list\" to show the commands.\n");
        return 2;
    }
    return wc_run(argc - 1, argv + 1);
}
