/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * awake.cpp - The "awake" applet. Keeps the computer awake for a time,
 * until a clock time, while a process runs, or until CTRL+C, as
 * PowerToys Awake does.
 *
 * Usage: awake [-d] [-t minutes | -u HH:MM | -p pid]
 *   -d  Also keep the display on.
 *   -t  Stop after this number of minutes.
 *   -u  Stop at this local time (today, or tomorrow if the time is
 *       past).
 *   -p  Stop when the process with this ID stops.
 *
 * On Windows 98, 2000 and later, the applet uses
 * SetThreadExecutionState. On all versions, a hidden window refuses
 * the requests to suspend, and with -d the applet turns off the
 * screen saver and the monitor power saving until it stops.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbscreen.h"
#include "../lib/nbutil.h"

#define AW_ES_SYSTEM_REQUIRED 0x00000001UL
#define AW_ES_DISPLAY_REQUIRED 0x00000002UL
#define AW_ES_CONTINUOUS 0x80000000UL
#define AW_PBT_APMQUERYSUSPEND 0x0000
#define AW_BROADCAST_QUERY_DENY 0x424D5144

typedef DWORD(WINAPI *aw_state_fn)(DWORD);

/* The stop event that CTRL+C sets. */
static HANDLE aw_stop;

/*
 * Console control handler: sets the stop event on CTRL+C, CTRL+BREAK
 * and the close of the console.
 */
static BOOL WINAPI aw_ctrl(DWORD type)
{
    (void)type;
    SetEvent(aw_stop);
    return TRUE;
}

/*
 * Window procedure of the hidden window. Refuses the requests of
 * Windows to suspend the computer.
 */
static LRESULT CALLBACK aw_proc(HWND wnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_POWERBROADCAST && wp == AW_PBT_APMQUERYSUSPEND)
        return AW_BROADCAST_QUERY_DENY;
    return DefWindowProcA(wnd, msg, wp, lp);
}

/*
 * Calculates the milliseconds from now to the local time HH:MM, today
 * or tomorrow. Returns FALSE if the text is not a time.
 */
static BOOL aw_until(const char *text, DWORD *ms)
{
    unsigned h, m;
    char extra;
    SYSTEMTIME now;
    long secs;

    if (sscanf(text, "%u:%u%c", &h, &m, &extra) != 2 || h > 23 || m > 59)
        return FALSE;
    GetLocalTime(&now);
    secs = (long)(h * 3600 + m * 60) - (long)(now.wHour * 3600 + now.wMinute * 60 + now.wSecond);
    if (secs <= 0)
        secs += 24 * 3600;
    *ms = (DWORD)secs * 1000UL;
    return TRUE;
}

/*
 * Entry function of the "awake" applet.
 */
int nb_applet_awake(int argc, char **argv)
{
    aw_state_fn state = (aw_state_fn)(void *)nb_proc("kernel32.dll", "SetThreadExecutionState");
    struct nb_getopt go;
    unsigned long minutes = 0, pid = 0;
    DWORD limit = INFINITE, start, flags;
    BOOL display = FALSE, bad = FALSE, saver = FALSE, low = FALSE, off = FALSE;
    HANDLE proc = NULL, waits[2];
    HWND wnd;
    int c, modes = 0, result = 0;

    memset(&go, 0, sizeof go);
    while ((c = nb_getopt(argc, argv, "dt:u:p:", &go)) != -1) {
        if (c == 'd') {
            display = TRUE;
        } else if (c == 't' && nb_parse_ulong(go.arg, &minutes) && minutes >= 1 &&
                   minutes <= 7 * 24 * 60) {
            limit = minutes * 60000UL;
            modes++;
        } else if (c == 'u' && aw_until(go.arg, &limit)) {
            modes++;
        } else if (c == 'p' && nb_parse_ulong(go.arg, &pid) && pid != 0) {
            modes++;
        } else {
            bad = TRUE;
        }
    }
    if (bad || modes > 1 || go.index < argc) {
        fprintf(stderr, "Usage: awake [-d] [-t minutes | -u HH:MM | -p pid]\n"
                        "  -d  Also keep the display on.\n");
        return 2;
    }
    if (pid != 0) {
        proc = OpenProcess(SYNCHRONIZE, FALSE, pid);
        if (proc == NULL) {
            nb_win_error("awake", "cannot open the process", GetLastError());
            return 1;
        }
    }
    aw_stop = CreateEventA(NULL, TRUE, FALSE, NULL);
    SetConsoleCtrlHandler(aw_ctrl, TRUE);
    wnd = nb_hidden_window("neobox.awake", aw_proc);
    flags = AW_ES_CONTINUOUS | AW_ES_SYSTEM_REQUIRED | (display ? AW_ES_DISPLAY_REQUIRED : 0);
    if (state != NULL)
        state(flags);
    if (display) {
        /* Turn the screen saver and the power saving of the monitor off
           for this session only (no SPIF_UPDATEINIFILE). */
        SystemParametersInfoA(SPI_GETSCREENSAVEACTIVE, 0, &saver, 0);
        SystemParametersInfoA(SPI_GETLOWPOWERACTIVE, 0, &low, 0);
        SystemParametersInfoA(SPI_GETPOWEROFFACTIVE, 0, &off, 0);
        SystemParametersInfoA(SPI_SETSCREENSAVEACTIVE, FALSE, NULL, 0);
        SystemParametersInfoA(SPI_SETLOWPOWERACTIVE, FALSE, NULL, 0);
        SystemParametersInfoA(SPI_SETPOWEROFFACTIVE, FALSE, NULL, 0);
    }
    printf("The computer stays awake%s", display ? " with the display on" : "");
    if (pid != 0)
        printf(" while process %lu runs", pid);
    else if (limit != INFINITE)
        printf(" for %lu minutes", (unsigned long)((limit + 59999UL) / 60000UL));
    printf(". Press CTRL+C to stop.\n");
    fflush(stdout);

    waits[0] = aw_stop;
    waits[1] = proc;
    start = GetTickCount();
    for (;;) {
        DWORD elapsed = GetTickCount() - start, left, r;
        if (limit != INFINITE && elapsed >= limit)
            break;
        left = limit == INFINITE ? 60000 : limit - elapsed;
        if (left > 60000)
            left = 60000;
        r = MsgWaitForMultipleObjects(proc != NULL ? 2 : 1, waits, FALSE, left, QS_ALLINPUT);
        if (r == WAIT_OBJECT_0 || r == WAIT_OBJECT_0 + 1)
            break;
        if (r == WAIT_OBJECT_0 + (proc != NULL ? 2 : 1)) {
            MSG msg;
            while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE))
                DispatchMessageA(&msg);
        } else if (r == WAIT_FAILED) {
            result = 1;
            break;
        }
        /* Windows 95 and NT 4.0 have no SetThreadExecutionState. Their
           idle timers count input only; the window keeps them from a
           suspend. Renew the state now and then for the others. */
        if (state != NULL)
            state(flags);
    }

    if (state != NULL)
        state(AW_ES_CONTINUOUS);
    if (display) {
        SystemParametersInfoA(SPI_SETSCREENSAVEACTIVE, saver, NULL, 0);
        SystemParametersInfoA(SPI_SETLOWPOWERACTIVE, low, NULL, 0);
        SystemParametersInfoA(SPI_SETPOWEROFFACTIVE, off, NULL, 0);
    }
    if (wnd != NULL)
        DestroyWindow(wnd);
    if (proc != NULL)
        CloseHandle(proc);
    SetConsoleCtrlHandler(aw_ctrl, FALSE);
    CloseHandle(aw_stop);
    printf("The computer can sleep again.\n");
    return result;
}
