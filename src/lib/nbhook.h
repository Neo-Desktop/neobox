/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * nbhook.h - One low-level keyboard and mouse hook for each applet,
 * with a list of listeners, and functions that send input.
 *
 * The low-level hooks need NT 4.0 SP3 or later. On Windows 9x,
 * nb_hook_start returns FALSE and the applet uses hot keys only.
 *
 * Windows calls the hook on the thread that installed it, in its
 * message loop. Windows removes a hook that takes too long, so
 * on_input must be fast: it only decides whether to keep the event.
 * A listener with NB_HOOK_DEFER also gets each event in on_deferred,
 * from a ring buffer, after the hook has returned.
 */
#ifndef NB_HOOK_H
#define NB_HOOK_H

#include <windows.h>

/* The kinds of input of a listener (the mask). */
#define NB_HOOK_KEYBOARD 0x01 /* Keyboard events. */
#define NB_HOOK_MOUSE 0x02    /* Mouse events. */
#define NB_HOOK_DEFER 0x04    /* Also call on_deferred after the hook. */

/* The message that nb_hook_start posts when the ring has events. */
#define NB_HOOK_MSG (WM_APP + 0x3A0)

/* The dwExtraInfo of input that neobox sends. Listeners skip it. */
#define NB_INPUT_TAG 0x4E42494EUL

/* One keyboard or mouse event. */
struct nb_input_event {
    int kind;         /* NB_HOOK_KEYBOARD or NB_HOOK_MOUSE. */
    UINT msg;         /* WM_KEYDOWN, WM_KEYUP, WM_SYSKEYDOWN, WM_SYSKEYUP or a WM_ mouse message. */
    DWORD vk;         /* The virtual key (keyboard). */
    DWORD scan;       /* The scan code (keyboard). */
    DWORD flags;      /* The LLKHF_ or LLMHF_ flags. */
    POINT pt;         /* The pointer position in screen pixels (mouse). */
    DWORD data;       /* The wheel delta or the X button (mouse). */
    DWORD time;       /* The time stamp in milliseconds. */
    BOOL own;         /* TRUE for input that neobox sent (NB_INPUT_TAG). */
};

/*
 * A listener of the hook. A listener class overrides on_input,
 * on_deferred or both. The default functions keep the event and do
 * nothing.
 */
class nb_input_listener {
public:
    /*
     * Makes a listener for the kinds of input in mask (NB_HOOK_*).
     */
    explicit nb_input_listener(DWORD mask) : mask_(mask), next_(NULL) {}

    /*
     * Called in the hook for each event. Returns TRUE to remove the
     * event, so that no other program gets it.
     */
    virtual BOOL on_input(const struct nb_input_event &e);

    /*
     * Called from nb_hook_pump for each event, if the mask has
     * NB_HOOK_DEFER.
     */
    virtual void on_deferred(const struct nb_input_event &e);

    DWORD mask_;              /* The NB_HOOK_* flags. */
    nb_input_listener *next_; /* The next listener in the list. */

protected:
    /*
     * The destructor. A listener is not deleted through this class.
     */
    ~nb_input_listener() {}
};

/*
 * Adds a listener to the list. Add the listeners before nb_hook_start.
 */
void nb_hook_add(nb_input_listener *l);

/*
 * Removes a listener from the list.
 */
void nb_hook_remove(nb_input_listener *l);

/*
 * Installs the hooks that the listeners need. NB_HOOK_MSG goes to
 * notify (can be NULL if no listener defers). Returns FALSE if
 * Windows has no low-level hooks (Windows 9x and NT 4.0 before SP3)
 * or the install fails.
 */
BOOL nb_hook_start(HWND notify);

/*
 * Removes the hooks.
 */
void nb_hook_stop(void);

/*
 * Gives each event of the ring to the deferring listeners. Call it on
 * NB_HOOK_MSG.
 */
void nb_hook_pump(void);

/*
 * Gives one event to the listeners, as the hook does. Returns TRUE if
 * a listener removes the event. The tests and the benchmark use it.
 */
BOOL nb_hook_dispatch(const struct nb_input_event *e);

/*
 * Returns the number of events that the ring lost because it was full.
 */
DWORD nb_hook_lost(void);

/*
 * Sends a key push (up FALSE) or release (up TRUE) of the virtual key
 * vk, with NB_INPUT_TAG. Uses SendInput, or keybd_event on Windows 95.
 */
void nb_send_key(UINT vk, BOOL up);

/*
 * Types the UTF-16 character ch with KEYEVENTF_UNICODE. Returns FALSE
 * if Windows cannot (Windows 9x and NT 4.0).
 */
BOOL nb_send_unicode(WCHAR ch);

/*
 * Sends a mouse button event: msg is WM_LBUTTONDOWN, WM_LBUTTONUP,
 * WM_RBUTTONDOWN, WM_RBUTTONUP, WM_MBUTTONDOWN or WM_MBUTTONUP.
 */
void nb_send_mouse_button(UINT msg);

#endif
