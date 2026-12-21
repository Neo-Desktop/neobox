/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * nbresident.cpp - The base class of the applets that stay in the
 * notification area, and the place of the setting files.
 */
#include "nbresident.h"

#include <stdio.h>
#include <string.h>

#include "nbhook.h"
#include "nbutil.h"

#define NBR_TRAY_MSG (WM_APP + 0x3A1)
#define NBR_MAX_MENU 32

/*
 * Writes the window class name of the applet name into buf.
 */
static void nbr_class(const char *name, char *buf, size_t size)
{
    _snprintf(buf, size, "neobox.%s.resident", name);
    buf[size - 1] = '\0';
}

/*
 * Makes the applet object. name is the applet name, for example
 * "grabmove". It names the window class and the one-copy mutex.
 */
nb_resident::nb_resident(const char *name) : name_(name), wnd_(NULL)
{
    memset(&tray_, 0, sizeof tray_);
}

/* The default functions of the base class. */

/*
 * The default on_start: returns TRUE.
 */
BOOL nb_resident::on_start(void)
{
    return TRUE;
}

/*
 * The default on_stop: does nothing.
 */
void nb_resident::on_stop(void)
{
}

/*
 * The default on_hotkey: does nothing.
 */
void nb_resident::on_hotkey(int id)
{
    (void)id;
}

/*
 * The default on_command: does nothing.
 */
void nb_resident::on_command(UINT id)
{
    (void)id;
}

/*
 * The default on_timer: does nothing.
 */
void nb_resident::on_timer(UINT_PTR id)
{
    (void)id;
}

/*
 * The default menu: no items.
 */
int nb_resident::menu(const struct nb_menu_item **items)
{
    *items = NULL;
    return 0;
}

/*
 * The default on_message: handles nothing.
 */
LRESULT nb_resident::on_message(UINT msg, WPARAM wp, LPARAM lp, BOOL *handled)
{
    (void)msg;
    (void)wp;
    (void)lp;
    *handled = FALSE;
    return 0;
}

/*
 * Ends the message loop of this copy.
 */
void nb_resident::quit(void)
{
    if (wnd_ != NULL)
        DestroyWindow(wnd_);
}

/*
 * The window procedure of the hidden window. It sends the messages to
 * the object.
 */
LRESULT CALLBACK nb_resident::proc(HWND wnd, UINT msg, WPARAM wp, LPARAM lp)
{
    nb_resident *self;
    BOOL handled = FALSE;
    LRESULT r;

    if (msg == WM_NCCREATE) {
        self = (nb_resident *)((CREATESTRUCTA *)lp)->lpCreateParams;
        SetWindowLongPtrA(wnd, GWLP_USERDATA, (LONG_PTR)self);
        self->wnd_ = wnd;
    }
    self = (nb_resident *)GetWindowLongPtrA(wnd, GWLP_USERDATA);
    if (self == NULL)
        return DefWindowProcA(wnd, msg, wp, lp);
    switch (msg) {
    case WM_HOTKEY:
        self->on_hotkey((int)wp);
        return 0;
    case WM_TIMER:
        self->on_timer((UINT_PTR)wp);
        return 0;
    case NB_HOOK_MSG:
        nb_hook_pump();
        return 0;
    case NBR_TRAY_MSG:
        if (lp == WM_RBUTTONUP || lp == WM_LBUTTONUP) {
            struct nb_menu_item all[NBR_MAX_MENU];
            const struct nb_menu_item *items;
            int n = self->menu(&items), i, k = 0;
            for (i = 0; i < n && k < NBR_MAX_MENU - 2; i++)
                all[k++] = items[i];
            if (k > 0) {
                all[k].id = 0;
                all[k++].text = NULL;
            }
            all[k].id = NB_RESIDENT_EXIT;
            all[k++].text = "E&xit";
            nb_tray_menu(wnd, all, k);
        }
        return 0;
    case WM_COMMAND:
        if (LOWORD(wp) == NB_RESIDENT_EXIT)
            DestroyWindow(wnd);
        else
            self->on_command(LOWORD(wp));
        return 0;
    case WM_CLOSE:
        DestroyWindow(wnd);
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    default:
        r = self->on_message(msg, wp, lp, &handled);
        return handled ? r : DefWindowProcA(wnd, msg, wp, lp);
    }
}

/*
 * Starts the applet. It makes sure that only one copy runs and makes the
 * hidden window. It calls on_start and adds the tray icon with the text
 * tip (NULL for no icon). Then it runs the message loop until Exit or "-x".
 * Returns the exit code: 0, or 1 on failure.
 */
int nb_resident::run(const char *tip)
{
    char cls[64], mutex[64];
    WNDCLASSA wc;
    HINSTANCE inst = GetModuleHandleA(NULL);

    nbr_class(name_, cls, sizeof cls);
    _snprintf(mutex, sizeof mutex, "neobox.%s.instance", name_);
    mutex[sizeof mutex - 1] = '\0';
    if (!nb_single_instance(mutex)) {
        fprintf(stderr, "%s: it is already running (\"%s -x\" stops it)\n", name_, name_);
        return 1;
    }
    memset(&wc, 0, sizeof wc);
    wc.lpfnWndProc = proc;
    wc.hInstance = inst;
    wc.lpszClassName = cls;
    RegisterClassA(&wc);
    if (CreateWindowExA(0, cls, cls, WS_POPUP, 0, 0, 0, 0, NULL, NULL, inst, this) == NULL) {
        fprintf(stderr, "%s: cannot open the window\n", name_);
        return 1;
    }
    if (!on_start()) {
        DestroyWindow(wnd_);
        wnd_ = NULL;
        return 1;
    }
    if (tip != NULL)
        nb_tray_add(&tray_, wnd_, NBR_TRAY_MSG, tip);
    nb_message_loop();
    on_stop();
    nb_hook_stop();
    nb_tray_remove(&tray_);
    wnd_ = NULL;
    return 0;
}

/*
 * Ends the running copy of the applet name. Returns 0 if a copy runs, else 1.
 */
int nb_resident::stop(const char *name)
{
    char cls[64];
    HWND w;

    nbr_class(name, cls, sizeof cls);
    w = FindWindowA(cls, NULL);
    if (w == NULL) {
        fprintf(stderr, "%s: it is not running\n", name);
        return 1;
    }
    PostMessageA(w, WM_CLOSE, 0, 0);
    return 0;
}

/*
 * Writes the path of the setting file file into buf (size bytes) and
 * makes its folder. The folder is %NEOBOX_CONFIG% if it has a value, else
 * %APPDATA%\neobox, else the folder of neobox.exe (Windows 9x).
 */
void nb_config_path(const char *file, char *buf, size_t size)
{
    char dir[MAX_PATH];
    DWORD n = GetEnvironmentVariableA("NEOBOX_CONFIG", dir, sizeof dir);

    if (n == 0 || n >= sizeof dir) {
        n = GetEnvironmentVariableA("APPDATA", dir, sizeof dir);
        if (n > 0 && n < sizeof dir - 8) {
            lstrcatA(dir, "\\neobox");
        } else {
            char *slash;
            GetModuleFileNameA(NULL, dir, sizeof dir);
            slash = strrchr(dir, '\\');
            if (slash != NULL)
                *slash = '\0';
        }
    }
    CreateDirectoryA(dir, NULL);
    _snprintf(buf, size, "%s\\%s", dir, file);
    buf[size - 1] = '\0';
}
