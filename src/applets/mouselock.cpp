/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * mouselock.cpp - The "mouselock" applet. Holds a mouse button down
 * after a long push, as Mouse Button Lock of PowerToys does. Then you
 * can drag or select without holding the button.
 *
 * Usage: mouselock [-b left|right] [-t ms]
 *        mouselock -x
 *
 * Push the button and hold it for the time (1200 ms) without a move:
 * the button stays down after you release it. The next click releases
 * it. The applet stays in the notification area.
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

#define ML_SLOP 4 /* The largest move in pixels of a long push. */

/* The mouselock applet: a resident applet and a hook listener. */
class ml_app final : public nb_resident, public nb_input_listener {
public:
    /*
     * Makes the applet for a button (left TRUE: the left button) and
     * the push time ms.
     */
    ml_app(BOOL left, DWORD ms)
        : nb_resident("mouselock"), nb_input_listener(NB_HOOK_MOUSE),
          down_msg(left ? WM_LBUTTONDOWN : WM_RBUTTONDOWN),
          up_msg(left ? WM_LBUTTONUP : WM_RBUTTONUP), hold_ms(ms)
    {
    }

protected:
    /*
     * Starts the mouse hook.
     */
    BOOL on_start(void) override;

    /*
     * Releases a locked button.
     */
    void on_stop(void) override;

    /*
     * Locks the button after a long push and releases it at the next
     * click.
     */
    BOOL on_input(const nb_input_event &e) override;

private:
    UINT down_msg, up_msg;  /* The messages of the button. */
    DWORD hold_ms;          /* The push time that locks. */
    DWORD down_at = 0;      /* When the button went down. */
    POINT down_pt = {0, 0}; /* Where the button went down. */
    BOOL pushed = FALSE;    /* The button is down now. */
    BOOL moved = FALSE;     /* The pointer moved since the push. */
    BOOL locked = FALSE;    /* The button is locked. */
    BOOL releasing = FALSE; /* The click that releases the lock runs. */
};

/*
 * Starts the mouse hook.
 */
BOOL ml_app::on_start(void)
{
    nb_hook_add(this);
    if (!nb_hook_start(wnd_)) {
        fprintf(stderr, "mouselock: Windows has no low-level mouse hook (NT 4.0 SP3 or later)\n");
        return FALSE;
    }
    return TRUE;
}

/*
 * Releases a locked button.
 */
void ml_app::on_stop(void)
{
    if (locked)
        nb_send_mouse_button(up_msg);
    locked = FALSE;
}

/*
 * Locks the button after a long push and releases it at the next
 * click.
 */
BOOL ml_app::on_input(const nb_input_event &e)
{
    if (e.own)
        return FALSE;
    if (e.msg == WM_MOUSEMOVE) {
        if (pushed && (e.pt.x - down_pt.x > ML_SLOP || down_pt.x - e.pt.x > ML_SLOP ||
                       e.pt.y - down_pt.y > ML_SLOP || down_pt.y - e.pt.y > ML_SLOP))
            moved = TRUE;
        return FALSE;
    }
    if (e.msg == down_msg) {
        if (locked) {
            /* The click that releases: remove its push, keep its release. */
            locked = FALSE;
            releasing = TRUE;
            return TRUE;
        }
        pushed = TRUE;
        moved = FALSE;
        down_at = e.time;
        down_pt = e.pt;
        return FALSE;
    }
    if (e.msg == up_msg) {
        if (releasing) {
            releasing = FALSE;
            return FALSE;
        }
        pushed = FALSE;
        if (!moved && e.time - down_at >= hold_ms) {
            /* Remove the release: the button stays down for the other programs. */
            locked = TRUE;
            MessageBeep(MB_OK);
            return TRUE;
        }
    }
    return FALSE;
}

/*
 * Entry function of the "mouselock" applet.
 */
int nb_applet_mouselock(int argc, char **argv)
{
    struct nb_getopt go;
    unsigned long ms = 1200;
    BOOL left = TRUE, bad = FALSE;
    int c;

    if (argc == 2 && strcmp(argv[1], "-x") == 0)
        return nb_resident::stop("mouselock");
    memset(&go, 0, sizeof go);
    while ((c = nb_getopt(argc, argv, "b:t:", &go)) != -1) {
        if (c == 'b' && _stricmp(go.arg, "left") == 0)
            left = TRUE;
        else if (c == 'b' && _stricmp(go.arg, "right") == 0)
            left = FALSE;
        else if (c == 't' && nb_parse_ulong(go.arg, &ms) && ms >= 200 && ms <= 10000)
            ;
        else
            bad = TRUE;
    }
    if (bad || go.index != argc) {
        fprintf(stderr, "Usage: mouselock [-b left|right] [-t ms]\n"
                        "       mouselock -x\n");
        return 2;
    }
    ml_app app(left, ms);
    return app.run("neobox mouselock");
}
