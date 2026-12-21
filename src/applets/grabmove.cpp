/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * grabmove.cpp - The "grabmove" applet. Moves and resizes windows from
 * any point in them, as Grab and Move of PowerToys does.
 *
 * Usage: grabmove [-k alt|win]
 *        grabmove -x
 *
 * The applet stays in the notification area. Hold the key (ALT is the
 * default) and drag with the left button to move the window under the
 * pointer. Drag with the right button to resize it from the nearest
 * corner. "grabmove -x" stops the running copy.
 *
 * The applet uses a low-level mouse hook: NT 4.0 SP3 or later.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbhook.h"
#include "../lib/nbresident.h"
#include "../lib/nbutil.h"
#include "../lib/nbwinpos.h"

#define GM_MIN_SIZE 80 /* The smallest window size of a resize. */

/* The grabmove applet: a resident applet and a hook listener. */
class gm_app final : public nb_resident, public nb_input_listener {
public:
    /*
     * Makes the applet for the modifier key vk (VK_MENU or VK_LWIN).
     */
    explicit gm_app(UINT vk)
        : nb_resident("grabmove"), nb_input_listener(NB_HOOK_MOUSE | NB_HOOK_DEFER), key(vk)
    {
    }

protected:
    /*
     * Starts the mouse hook.
     */
    BOOL on_start(void) override;

    /*
     * Starts and ends a drag. Removes the button events of a drag.
     */
    BOOL on_input(const nb_input_event &e) override;

    /*
     * Moves or resizes the window for a pointer move of a drag.
     */
    void on_deferred(const nb_input_event &e) override;

private:
    /*
     * Returns TRUE if the modifier key is down.
     */
    BOOL key_down(void) const;

    UINT key;               /* The modifier key. */
    HWND target = NULL;     /* The window of the drag, or NULL. */
    BOOL resize = FALSE;    /* TRUE for a resize, FALSE for a move. */
    UINT up_msg = 0;        /* The button-up message that ends the drag. */
    POINT start = {0, 0};   /* The pointer at the start of the drag. */
    RECT frame0 = {0, 0, 0, 0}; /* The frame at the start of the drag. */
    BOOL left = FALSE;      /* A resize moves the left edge. */
    BOOL top = FALSE;       /* A resize moves the top edge. */
};

/*
 * Returns TRUE if the modifier key is down.
 */
BOOL gm_app::key_down(void) const
{
    if (key == VK_LWIN)
        return ((GetAsyncKeyState(VK_LWIN) | GetAsyncKeyState(VK_RWIN)) & 0x8000) != 0;
    return (GetAsyncKeyState(VK_MENU) & 0x8000) != 0;
}

/*
 * Starts the mouse hook.
 */
BOOL gm_app::on_start(void)
{
    nb_hook_add(this);
    if (!nb_hook_start(wnd_)) {
        fprintf(stderr, "grabmove: Windows has no low-level mouse hook (NT 4.0 SP3 or later)\n");
        return FALSE;
    }
    return TRUE;
}

/*
 * Starts and ends a drag. Removes the button events of a drag.
 */
BOOL gm_app::on_input(const nb_input_event &e)
{
    if (e.own)
        return FALSE;
    if (target != NULL) {
        if (e.msg == up_msg) {
            target = NULL;
            /*
             * The release of the key after a drag must not open the
             * Start menu (Win) or the menu bar (ALT): a CTRL tap stops it.
             */
            nb_send_key(VK_CONTROL, FALSE);
            nb_send_key(VK_CONTROL, TRUE);
            return TRUE;
        }
        return e.msg == WM_LBUTTONDOWN || e.msg == WM_RBUTTONDOWN;
    }
    if ((e.msg == WM_LBUTTONDOWN || e.msg == WM_RBUTTONDOWN) && key_down()) {
        HWND w = nb_window_at(e.pt), shell = GetShellWindow();
        if (w == NULL || w == shell || w == GetDesktopWindow() || IsZoomed(w))
            return FALSE;
        target = w;
        resize = e.msg == WM_RBUTTONDOWN;
        up_msg = resize ? WM_RBUTTONUP : WM_LBUTTONUP;
        start = e.pt;
        nb_window_frame(w, &frame0);
        left = e.pt.x < (frame0.left + frame0.right) / 2;
        top = e.pt.y < (frame0.top + frame0.bottom) / 2;
        return TRUE;
    }
    return FALSE;
}

/*
 * Moves or resizes the window for a pointer move of a drag.
 */
void gm_app::on_deferred(const nb_input_event &e)
{
    RECT r = frame0;
    LONG dx, dy;

    if (target == NULL || e.msg != WM_MOUSEMOVE)
        return;
    dx = e.pt.x - start.x;
    dy = e.pt.y - start.y;
    if (!resize) {
        OffsetRect(&r, dx, dy);
    } else {
        if (left)
            r.left = r.right - GM_MIN_SIZE < r.left + dx ? r.right - GM_MIN_SIZE : r.left + dx;
        else
            r.right = r.left + GM_MIN_SIZE > r.right + dx ? r.left + GM_MIN_SIZE : r.right + dx;
        if (top)
            r.top = r.bottom - GM_MIN_SIZE < r.top + dy ? r.bottom - GM_MIN_SIZE : r.top + dy;
        else
            r.bottom = r.top + GM_MIN_SIZE > r.bottom + dy ? r.top + GM_MIN_SIZE : r.bottom + dy;
    }
    nb_window_move_frame(target, &r);
}

/*
 * Entry function of the "grabmove" applet.
 */
int nb_applet_grabmove(int argc, char **argv)
{
    struct nb_getopt go;
    UINT key = VK_MENU;
    int c;

    if (argc == 2 && strcmp(argv[1], "-x") == 0)
        return nb_resident::stop("grabmove");
    memset(&go, 0, sizeof go);
    while ((c = nb_getopt(argc, argv, "k:", &go)) != -1) {
        if (c == 'k' && _stricmp(go.arg, "alt") == 0)
            key = VK_MENU;
        else if (c == 'k' && _stricmp(go.arg, "win") == 0)
            key = VK_LWIN;
        else
            go.index = argc + 1;
    }
    if (go.index != argc) {
        fprintf(stderr, "Usage: grabmove [-k alt|win]\n"
                        "       grabmove -x\n");
        return 2;
    }
    gm_app app(key);
    return app.run(key == VK_LWIN ? "neobox grabmove (Win+drag)" : "neobox grabmove (Alt+drag)");
}
