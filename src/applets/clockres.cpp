/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * clockres.cpp - The "clockres" applet. Shows the resolution of the
 * system timer.
 *
 * The functions are the same as those of ClockRes.
 *
 * Usage: clockres
 *
 * On the NT family, the values come from NtQueryTimerResolution. On
 * Windows 9x, the applet shows the range of timeBeginPeriod.
 */
#include <stdio.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbutil.h"

/*
 * Writes a time in 100 ns units as milliseconds with three decimals.
 */
static void cr_line(const char *label, ULONG t100ns)
{
    unsigned long us = (unsigned long)(t100ns / 10UL);
    printf("%-18s %lu.%03lu ms\n", label, us / 1000UL, us % 1000UL);
}

/*
 * Entry function of the "clockres" applet.
 */
int nb_applet_clockres(int argc, char **argv)
{
    typedef LONG(WINAPI * res_fn)(PULONG, PULONG, PULONG);
    typedef UINT(WINAPI * caps_fn)(void *, UINT);
    res_fn query = (res_fn)(void *)nb_proc("ntdll.dll", "NtQueryTimerResolution");
    ULONG coarsest = 0, finest = 0, current = 0;

    (void)argv;
    if (argc > 1) {
        fprintf(stderr, "Usage: clockres\n");
        return 2;
    }
    printf("Clock resolution:\n");
    if (query != NULL && query(&coarsest, &finest, &current) >= 0) {
        cr_line("Maximum timer interval:", coarsest);
        cr_line("Minimum timer interval:", finest);
        cr_line("Current timer interval:", current);
        return 0;
    }
    {
        /* Windows 9x: TIMECAPS from timeGetDevCaps, in milliseconds. */
        caps_fn caps = (caps_fn)(void *)nb_proc("winmm.dll", "timeGetDevCaps");
        UINT tc[2] = {0, 0}; /* wPeriodMin, wPeriodMax */
        if (caps != NULL && caps(tc, sizeof tc) == 0) {
            printf("%-18s %u ms\n", "Finest timer period:", tc[0]);
            printf("%-18s %u ms\n", "Coarsest timer period:", tc[1]);
            return 0;
        }
    }
    fprintf(stderr, "clockres: Windows does not give the timer resolution\n");
    return 1;
}
