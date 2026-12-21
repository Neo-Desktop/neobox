/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * nbhook.cpp - The low-level keyboard and mouse hook, its listener
 * list and ring buffer, and the input functions.
 */
#include "nbhook.h"

#include <string.h>

#include "nbutil.h"

#define NBH_WH_KEYBOARD_LL 13
#define NBH_WH_MOUSE_LL 14
#define NBH_RING 256           /* The number of events in the ring (a power of 2). */
#define NBH_INJECTED_KEY 0x10  /* LLKHF_INJECTED. */
#define NBH_INJECTED_MOUSE 0x01 /* LLMHF_INJECTED. */

/* KBDLLHOOKSTRUCT, which old SDKs do not have. */
struct nbh_kbd {
    DWORD vk;         /* The virtual key. */
    DWORD scan;       /* The scan code. */
    DWORD flags;      /* The LLKHF_ flags. */
    DWORD time;       /* The time stamp. */
    ULONG_PTR extra;  /* The extra data of the sender. */
};

/* MSLLHOOKSTRUCT, which old SDKs do not have. */
struct nbh_mouse {
    POINT pt;         /* The position. */
    DWORD data;       /* The wheel delta or X button in the high word. */
    DWORD flags;      /* The LLMHF_ flags. */
    DWORD time;       /* The time stamp. */
    ULONG_PTR extra;  /* The extra data of the sender. */
};

/* The INPUT structure of SendInput, which old SDKs do not have. */
struct nbh_input {
    DWORD type; /* 0 mouse, 1 keyboard. */
    union {
        struct {
            LONG dx, dy;
            DWORD data, flags, time;
            ULONG_PTR extra;
        } mi; /* MOUSEINPUT. */
        struct {
            WORD vk, scan;
            DWORD flags, time;
            ULONG_PTR extra;
        } ki; /* KEYBDINPUT. */
    } u;
};

typedef UINT(WINAPI *nbh_send_fn)(UINT, struct nbh_input *, int);

/* The state of the hook. */
static struct {
    nb_input_listener *first;               /* The listener list. */
    HHOOK kbd, mouse;                       /* The installed hooks. */
    HWND notify;                            /* The window for NB_HOOK_MSG. */
    struct nb_input_event ring[NBH_RING];   /* The deferred events. */
    unsigned head, tail;                    /* Write and read positions. */
    DWORD lost;                             /* Events lost on a full ring. */
    DWORD defer_mask;                       /* The kinds that a listener defers. */
} nbh;

/*
 * The default on_input: keeps the event.
 */
BOOL nb_input_listener::on_input(const struct nb_input_event &e)
{
    (void)e;
    return FALSE;
}

/*
 * The default on_deferred: does nothing.
 */
void nb_input_listener::on_deferred(const struct nb_input_event &e)
{
    (void)e;
}

/*
 * Calculates which kinds of input a listener defers.
 */
static void nbh_update_mask(void)
{
    nb_input_listener *l;

    nbh.defer_mask = 0;
    for (l = nbh.first; l != NULL; l = l->next_)
        if (l->mask_ & NB_HOOK_DEFER)
            nbh.defer_mask |= l->mask_ & (NB_HOOK_KEYBOARD | NB_HOOK_MOUSE);
}

/*
 * Adds a listener to the list. Add the listeners before nb_hook_start.
 */
void nb_hook_add(nb_input_listener *l)
{
    nb_input_listener **p = &nbh.first;

    /* Keep the order of the adds: the first listener gets events first. */
    while (*p != NULL)
        p = &(*p)->next_;
    l->next_ = NULL;
    *p = l;
    nbh_update_mask();
}

/*
 * Removes a listener from the list.
 */
void nb_hook_remove(nb_input_listener *l)
{
    nb_input_listener **p;

    for (p = &nbh.first; *p != NULL; p = &(*p)->next_)
        if (*p == l) {
            *p = l->next_;
            break;
        }
    nbh_update_mask();
}

/*
 * Gives one event to the listeners, as the hook does. Returns TRUE if
 * a listener removes the event. The tests and the benchmark use it.
 */
BOOL nb_hook_dispatch(const struct nb_input_event *e)
{
    nb_input_listener *l;
    BOOL eat = FALSE;

    for (l = nbh.first; l != NULL && !eat; l = l->next_)
        if (l->mask_ & e->kind)
            eat = l->on_input(*e);
    if (nbh.defer_mask & e->kind) {
        if (nbh.head - nbh.tail >= NBH_RING) {
            nbh.lost++;
        } else {
            BOOL was_empty = nbh.head == nbh.tail;
            nbh.ring[nbh.head & (NBH_RING - 1)] = *e;
            nbh.head++;
            /* One message for a group of events keeps the queue short. */
            if (was_empty && nbh.notify != NULL)
                PostMessageA(nbh.notify, NB_HOOK_MSG, 0, 0);
        }
    }
    return eat;
}

/*
 * Gives each event of the ring to the deferring listeners. Call it on
 * NB_HOOK_MSG.
 */
void nb_hook_pump(void)
{
    while (nbh.tail != nbh.head) {
        struct nb_input_event e = nbh.ring[nbh.tail & (NBH_RING - 1)];
        nb_input_listener *l;
        nbh.tail++;
        for (l = nbh.first; l != NULL; l = l->next_)
            if ((l->mask_ & NB_HOOK_DEFER) && (l->mask_ & e.kind))
                l->on_deferred(e);
    }
}

/*
 * Returns the number of events that the ring lost because it was full.
 */
DWORD nb_hook_lost(void)
{
    return nbh.lost;
}

/*
 * The low-level keyboard hook procedure.
 */
static LRESULT CALLBACK nbh_kbd_proc(int code, WPARAM wp, LPARAM lp)
{
    if (code == HC_ACTION) {
        const struct nbh_kbd *k = (const struct nbh_kbd *)lp;
        struct nb_input_event e;
        e.kind = NB_HOOK_KEYBOARD;
        e.msg = (UINT)wp;
        e.vk = k->vk;
        e.scan = k->scan;
        e.flags = k->flags;
        e.pt.x = e.pt.y = 0;
        e.data = 0;
        e.time = k->time;
        e.own = (k->flags & NBH_INJECTED_KEY) && k->extra == NB_INPUT_TAG;
        if (nb_hook_dispatch(&e))
            return 1;
    }
    return CallNextHookEx(nbh.kbd, code, wp, lp);
}

/*
 * The low-level mouse hook procedure.
 */
static LRESULT CALLBACK nbh_mouse_proc(int code, WPARAM wp, LPARAM lp)
{
    if (code == HC_ACTION) {
        const struct nbh_mouse *m = (const struct nbh_mouse *)lp;
        struct nb_input_event e;
        e.kind = NB_HOOK_MOUSE;
        e.msg = (UINT)wp;
        e.vk = 0;
        e.scan = 0;
        e.flags = m->flags;
        e.pt = m->pt;
        e.data = m->data;
        e.time = m->time;
        e.own = (m->flags & NBH_INJECTED_MOUSE) && m->extra == NB_INPUT_TAG;
        if (nb_hook_dispatch(&e))
            return 1;
    }
    return CallNextHookEx(nbh.mouse, code, wp, lp);
}

/*
 * Installs the hooks that the listeners need. NB_HOOK_MSG goes to
 * notify (can be NULL if no listener defers). Returns FALSE if
 * Windows has no low-level hooks (Windows 9x and NT 4.0 before SP3)
 * or the install fails.
 */
BOOL nb_hook_start(HWND notify)
{
    HINSTANCE inst = GetModuleHandleA(NULL);
    nb_input_listener *l;
    DWORD need = 0;

    if (nb_os_version()->platform != VER_PLATFORM_WIN32_NT)
        return FALSE;
    for (l = nbh.first; l != NULL; l = l->next_)
        need |= l->mask_;
    nbh.notify = notify;
    if (need & NB_HOOK_KEYBOARD) {
        nbh.kbd = SetWindowsHookExA(NBH_WH_KEYBOARD_LL, nbh_kbd_proc, inst, 0);
        if (nbh.kbd == NULL)
            return FALSE;
    }
    if (need & NB_HOOK_MOUSE) {
        nbh.mouse = SetWindowsHookExA(NBH_WH_MOUSE_LL, nbh_mouse_proc, inst, 0);
        if (nbh.mouse == NULL) {
            nb_hook_stop();
            return FALSE;
        }
    }
    return TRUE;
}

/*
 * Removes the hooks.
 */
void nb_hook_stop(void)
{
    if (nbh.kbd != NULL)
        UnhookWindowsHookEx(nbh.kbd);
    if (nbh.mouse != NULL)
        UnhookWindowsHookEx(nbh.mouse);
    nbh.kbd = NULL;
    nbh.mouse = NULL;
}

/*
 * Sends one INPUT with SendInput. Returns FALSE if Windows has no
 * SendInput (Windows 95 and NT 4.0 before SP3) or the send fails.
 */
static BOOL nbh_send(struct nbh_input *in)
{
    static nbh_send_fn send;
    static BOOL looked;

    if (!looked) {
        send = (nbh_send_fn)(void *)nb_proc("user32.dll", "SendInput");
        looked = TRUE;
    }
    return send != NULL && send(1, in, sizeof *in) == 1;
}

/*
 * Sends a key push (up FALSE) or release (up TRUE) of the virtual key
 * vk, with NB_INPUT_TAG. Uses SendInput, or keybd_event on Windows 95.
 */
void nb_send_key(UINT vk, BOOL up)
{
    struct nbh_input in;
    BYTE scan = (BYTE)MapVirtualKeyA(vk, 0);
    DWORD flags = up ? KEYEVENTF_KEYUP : 0;

    /* The arrow and editing keys are extended keys. */
    if ((vk >= VK_PRIOR && vk <= VK_DOWN) || vk == VK_INSERT || vk == VK_DELETE ||
        vk == VK_LWIN || vk == VK_RWIN || vk == VK_APPS || vk == VK_RCONTROL || vk == VK_RMENU)
        flags |= KEYEVENTF_EXTENDEDKEY;
    memset(&in, 0, sizeof in);
    in.type = 1;
    in.u.ki.vk = (WORD)vk;
    in.u.ki.scan = scan;
    in.u.ki.flags = flags;
    in.u.ki.extra = NB_INPUT_TAG;
    if (!nbh_send(&in))
        keybd_event((BYTE)vk, scan, flags, NB_INPUT_TAG);
}

/*
 * Types the UTF-16 character ch with KEYEVENTF_UNICODE. Returns FALSE
 * if Windows cannot (Windows 9x and NT 4.0).
 */
BOOL nb_send_unicode(WCHAR ch)
{
    struct nbh_input in;

    if (!nb_nt_at_least(5, 0))
        return FALSE;
    memset(&in, 0, sizeof in);
    in.type = 1;
    in.u.ki.scan = ch;
    in.u.ki.flags = 0x0004; /* KEYEVENTF_UNICODE */
    in.u.ki.extra = NB_INPUT_TAG;
    if (!nbh_send(&in))
        return FALSE;
    in.u.ki.flags |= KEYEVENTF_KEYUP;
    return nbh_send(&in);
}

/*
 * Sends a mouse button event: msg is WM_LBUTTONDOWN, WM_LBUTTONUP,
 * WM_RBUTTONDOWN, WM_RBUTTONUP, WM_MBUTTONDOWN or WM_MBUTTONUP.
 */
void nb_send_mouse_button(UINT msg)
{
    struct nbh_input in;
    DWORD flags;

    switch (msg) {
    case WM_LBUTTONDOWN: flags = MOUSEEVENTF_LEFTDOWN; break;
    case WM_LBUTTONUP: flags = MOUSEEVENTF_LEFTUP; break;
    case WM_RBUTTONDOWN: flags = MOUSEEVENTF_RIGHTDOWN; break;
    case WM_RBUTTONUP: flags = MOUSEEVENTF_RIGHTUP; break;
    case WM_MBUTTONDOWN: flags = MOUSEEVENTF_MIDDLEDOWN; break;
    case WM_MBUTTONUP: flags = MOUSEEVENTF_MIDDLEUP; break;
    default: return;
    }
    memset(&in, 0, sizeof in);
    in.type = 0;
    in.u.mi.flags = flags;
    in.u.mi.extra = NB_INPUT_TAG;
    if (!nbh_send(&in))
        mouse_event(flags, 0, 0, 0, NB_INPUT_TAG);
}
