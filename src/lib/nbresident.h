/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * nbresident.h - The base class of the applets that stay in the
 * notification area: one copy, a hidden window, the tray icon with a
 * menu, hot keys, the input hook and the message loop.
 *
 * An applet makes a subclass, overrides the functions that it needs,
 * and calls run(). "applet -x" calls nb_resident::stop() to end a
 * running copy. Also nb_config_path, the place of the setting files.
 */
#ifndef NB_RESIDENT_H
#define NB_RESIDENT_H

#include <stddef.h>
#include <windows.h>

#include "nbscreen.h"

/* The command ID of the "Exit" item, which the base class adds. */
#define NB_RESIDENT_EXIT 0x7FFF

/*
 * The base class of a resident applet.
 */
class nb_resident {
public:
    /*
     * Makes the applet object. name is the applet name, for example
     * "grabmove". It names the window class and the one-copy mutex.
     */
    explicit nb_resident(const char *name);

    /*
     * Starts the applet. It makes sure that only one copy runs and makes the
     * hidden window. It calls on_start and adds the tray icon with the
     * text tip (NULL for no icon). Then it runs the message loop until Exit or
     * "-x". Returns the exit code: 0, or 1 on failure.
     */
    int run(const char *tip);

    /*
     * Ends the running copy of the applet name. Returns 0 if a copy
     * runs, else 1.
     */
    static int stop(const char *name);

    /*
     * Ends the message loop of this copy.
     */
    void quit(void);

    /*
     * Returns the hidden window, or NULL before run().
     */
    HWND window(void) const { return wnd_; }

protected:
    /*
     * Called after the hidden window exists. Registers hot keys and
     * starts hooks. Returns FALSE to stop the applet (after it wrote
     * the reason). The default returns TRUE.
     */
    virtual BOOL on_start(void);

    /*
     * Called before the hidden window goes. The default does nothing.
     */
    virtual void on_stop(void);

    /*
     * Called on WM_HOTKEY with the hot key ID. The default does
     * nothing.
     */
    virtual void on_hotkey(int id);

    /*
     * Called for a command of the tray menu. The default does nothing.
     */
    virtual void on_command(UINT id);

    /*
     * Called for a WM_TIMER message with the timer ID. The default
     * does nothing.
     */
    virtual void on_timer(UINT_PTR id);

    /*
     * Gives the tray menu items without "Exit", which the base class
     * adds. Returns the number of items. The default has no items.
     */
    virtual int menu(const struct nb_menu_item **items);

    /*
     * Called for the other messages of the hidden window. Sets
     * *handled to TRUE if it handled msg. The default does nothing.
     */
    virtual LRESULT on_message(UINT msg, WPARAM wp, LPARAM lp, BOOL *handled);

    /*
     * The destructor. Applet objects are not deleted through this
     * class.
     */
    ~nb_resident() {}

    const char *name_; /* The applet name. */
    HWND wnd_;         /* The hidden window. */

private:
    /*
     * The window procedure of the hidden window. It sends the messages
     * to the object.
     */
    static LRESULT CALLBACK proc(HWND wnd, UINT msg, WPARAM wp, LPARAM lp);

    struct nb_tray tray_; /* The tray icon. */
};

/*
 * Writes the path of the setting file file into buf (size bytes) and
 * makes its folder. The folder is %NEOBOX_CONFIG% if it has a value, else
 * %APPDATA%\neobox, else the folder of neobox.exe (Windows 9x).
 */
void nb_config_path(const char *file, char *buf, size_t size);

#endif
