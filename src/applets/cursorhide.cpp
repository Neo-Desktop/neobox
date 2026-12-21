/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * cursorhide.cpp - The "cursorhide" applet. Hides the mouse pointer
 * when you do not move it, as CursorHide of PowerToys does.
 *
 * Usage: cursorhide [-t seconds] [-k hotkey]
 *        cursorhide -x
 *        cursorhide -u
 *
 * The applet stays in the notification area. After the time (3
 * seconds) without a pointer move, the pointer disappears. A move
 * shows it again. The hot key (Win+Shift+H) turns the hiding on and
 * off. -t 0 hides the pointer only with the hot key.
 *
 * The applet changes the system cursors to an empty cursor, and puts
 * the old cursors back when it stops, also after a crash. "cursorhide
 * -u" puts them back if a stop was not clean.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbhotkey.h"
#include "../lib/nbresident.h"
#include "../lib/nbutil.h"

#define CH_HOTKEY 1
#define CH_TIMER 1
#define CH_TICK 250 /* The time between two checks in milliseconds. */

/* The system cursors that the applet changes (OCR_ values). */
static const DWORD ch_ids[] = {
    32512, /* OCR_NORMAL */  32513, /* OCR_IBEAM */   32514, /* OCR_WAIT */
    32515, /* OCR_CROSS */   32516, /* OCR_UP */      32642, /* OCR_SIZENWSE */
    32643, /* OCR_SIZENESW */ 32644, /* OCR_SIZEWE */ 32645, /* OCR_SIZENS */
    32646, /* OCR_SIZEALL */ 32648, /* OCR_NO */      32649, /* OCR_HAND */
    32650, /* OCR_APPSTARTING */
};

static BOOL ch_hidden; /* The empty cursors are in use. */

/*
 * Puts the user's cursors back.
 */
static void ch_restore(void)
{
    SystemParametersInfoA(SPI_SETCURSORS, 0, NULL, 0);
    ch_hidden = FALSE;
}

/*
 * Changes all system cursors to an empty cursor.
 */
static void ch_hide(void)
{
    BYTE and_mask[128], xor_mask[128];
    HINSTANCE inst = GetModuleHandleA(NULL);
    size_t i;

    memset(and_mask, 0xFF, sizeof and_mask);
    memset(xor_mask, 0, sizeof xor_mask);
    for (i = 0; i < sizeof ch_ids / sizeof ch_ids[0]; i++) {
        /* SetSystemCursor takes the cursor, so each ID gets its own. */
        HCURSOR c = CreateCursor(inst, 0, 0, 32, 32, and_mask, xor_mask);
        if (c != NULL)
            SetSystemCursor(c, ch_ids[i]);
    }
    ch_hidden = TRUE;
}

/*
 * Puts the cursors back before a crash ends the process.
 */
static LONG WINAPI ch_crash(EXCEPTION_POINTERS *ep)
{
    (void)ep;
    if (ch_hidden)
        ch_restore();
    return EXCEPTION_CONTINUE_SEARCH;
}

/*
 * Puts the cursors back when the console closes or gets CTRL+C.
 */
static BOOL WINAPI ch_console(DWORD type)
{
    (void)type;
    if (ch_hidden)
        ch_restore();
    return FALSE;
}

/* The resident cursorhide applet. */
class ch_app final : public nb_resident {
public:
    /*
     * Makes the applet with the idle time ms (0: hot key only) and
     * the hot key text key.
     */
    ch_app(DWORD ms, const char *key) : nb_resident("cursorhide"), idle_ms(ms), hotkey(key) {}

protected:
    /*
     * Registers the hot key and starts the timer.
     */
    BOOL on_start(void) override;

    /*
     * Puts the cursors back.
     */
    void on_stop(void) override;

    /*
     * Turns the hiding on and off.
     */
    void on_hotkey(int id) override;

    /*
     * Hides the pointer after the idle time and shows it at a move.
     */
    void on_timer(UINT_PTR id) override;

private:
    DWORD idle_ms;           /* The idle time, or 0. */
    const char *hotkey;      /* The hot key text. */
    BOOL on = TRUE;          /* The hiding is on. */
    POINT last = {0, 0};     /* The pointer at the last check. */
    DWORD still_since = 0;   /* When the pointer stopped. */
    BOOL forced = FALSE;     /* The hot key hid the pointer (-t 0). */
};

/*
 * Registers the hot key and starts the timer.
 */
BOOL ch_app::on_start(void)
{
    if (!nb_hotkey_register(wnd_, CH_HOTKEY, hotkey, "cursorhide"))
        return FALSE;
    SetUnhandledExceptionFilter(ch_crash);
    SetConsoleCtrlHandler(ch_console, TRUE);
    GetCursorPos(&last);
    still_since = GetTickCount();
    SetTimer(wnd_, CH_TIMER, CH_TICK, NULL);
    return TRUE;
}

/*
 * Puts the cursors back.
 */
void ch_app::on_stop(void)
{
    if (ch_hidden)
        ch_restore();
}

/*
 * Turns the hiding on and off.
 */
void ch_app::on_hotkey(int id)
{
    if (id != CH_HOTKEY)
        return;
    if (idle_ms == 0) {
        forced = !forced;
        if (forced)
            ch_hide();
        else
            ch_restore();
        return;
    }
    on = !on;
    if (!on && ch_hidden)
        ch_restore();
    still_since = GetTickCount();
}

/*
 * Hides the pointer after the idle time and shows it at a move.
 */
void ch_app::on_timer(UINT_PTR id)
{
    POINT p;

    if (id != CH_TIMER)
        return;
    GetCursorPos(&p);
    if (p.x != last.x || p.y != last.y) {
        last = p;
        still_since = GetTickCount();
        if (ch_hidden && !forced)
            ch_restore();
        return;
    }
    if (on && idle_ms != 0 && !ch_hidden && GetTickCount() - still_since >= idle_ms)
        ch_hide();
}

/*
 * Entry function of the "cursorhide" applet.
 */
int nb_applet_cursorhide(int argc, char **argv)
{
    struct nb_getopt go;
    unsigned long secs = 3;
    const char *key = "Win+Shift+H";
    BOOL bad = FALSE;
    int c;

    if (argc == 2 && strcmp(argv[1], "-x") == 0)
        return nb_resident::stop("cursorhide");
    if (argc == 2 && strcmp(argv[1], "-u") == 0) {
        ch_restore();
        return 0;
    }
    memset(&go, 0, sizeof go);
    while ((c = nb_getopt(argc, argv, "t:k:", &go)) != -1) {
        if (c == 't' && nb_parse_ulong(go.arg, &secs) && secs <= 3600)
            ;
        else if (c == 'k')
            key = go.arg;
        else
            bad = TRUE;
    }
    if (bad || go.index != argc) {
        fprintf(stderr, "Usage: cursorhide [-t seconds] [-k hotkey]\n"
                        "       cursorhide -x\n"
                        "       cursorhide -u\n");
        return 2;
    }
    ch_app app(secs * 1000, key);
    return app.run("neobox cursorhide");
}
