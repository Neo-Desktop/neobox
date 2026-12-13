/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * uptime.cpp - The "uptime" applet. Writes the time since Windows started.
 */
#include <stdio.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbutil.h"

/*
 * Entry function of the "uptime" applet. Writes the time since Windows
 * started as "up D days, hh:mm:ss".
 */
int nb_applet_uptime(int argc, char **argv)
{
    ULONGLONG secs = nb_uptime_ms() / 1000ULL;

    (void)argc;
    (void)argv;
    printf("up %lu days, %02lu:%02lu:%02lu\n", (unsigned long)(secs / 86400ULL),
           (unsigned long)((secs / 3600ULL) % 24ULL),
           (unsigned long)((secs / 60ULL) % 60ULL), (unsigned long)(secs % 60ULL));
    return 0;
}
