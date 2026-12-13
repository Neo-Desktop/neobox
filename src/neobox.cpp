/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * neobox.cpp - The multi-call dispatcher of neobox.
 *
 * neobox runs the applet that the first argument names. For example,
 * "neobox uptime" runs the "uptime" applet. A springboard program
 * (springboard.cpp), such as uptime.exe, starts neobox in this way.
 *
 * This file uses only ANSI ("A") Windows functions, so that it operates
 * on Windows 95 and later.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "applet.h"

/*
 * The "list" applet. Writes the name and the summary of each applet,
 * and marks the applets that do not operate on this Windows family.
 * The build always includes it.
 */
static int nb_applet_list(int argc, char **argv)
{
    const struct nb_applet *a;
    unsigned family = nb_is_win9x() ? NB_OS_9X : NB_OS_NT;

    (void)argc;
    (void)argv;
    for (a = nb_applets; a->name != NULL; a++) {
        printf("%-12s %s%s\n", a->name, a->summary,
               (a->os & family) ? "" : " (not on this Windows)");
    }
    return 0;
}

/* The applet table, from applets.def and the NB_WITH_* definitions. */
const struct nb_applet nb_applets[] = {
    {"list", nb_applet_list, NB_OS_ALL, "Show the applets in this program"},
#define NB_APPLET(name, os, summary) {#name, nb_applet_##name, os, summary},
#include "applets.def"
#undef NB_APPLET
    {NULL, NULL, 0, NULL},
};

/*
 * Returns TRUE if the program operates on Windows 95, 98 or ME.
 * Returns FALSE if the program operates on the NT family.
 */
BOOL nb_is_win9x(void)
{
    /* GetVersion sets the high bit on Windows 9x and Win32s. */
    return (GetVersion() & 0x80000000UL) != 0;
}

/*
 * Finds the applet with the given name. The comparison ignores case.
 * Returns NULL if no applet has this name.
 */
static const struct nb_applet *nb_find_applet(const char *name)
{
    const struct nb_applet *a;

    for (a = nb_applets; a->name != NULL; a++) {
        if (_stricmp(a->name, name) == 0)
            return a;
    }
    return NULL;
}

/*
 * Runs an applet. If the applet does not operate on this Windows
 * family, writes an error and returns exit code 2.
 */
static int nb_run(const struct nb_applet *a, int argc, char **argv)
{
    unsigned family = nb_is_win9x() ? NB_OS_9X : NB_OS_NT;

    if ((a->os & family) == 0) {
        fprintf(stderr, "neobox: %s: this applet does not operate on this "
                        "version of Windows\n", a->name);
        return 2;
    }
    return a->main(argc, argv);
}

/*
 * Writes the usage text to standard output.
 */
static void nb_usage(void)
{
    printf("neobox - a multi-call toolbox for Windows 95 to Windows 11\n\n"
           "Usage: neobox APPLET [ARGUMENTS]\n"
           "   or: APPLET [ARGUMENTS]  (with the APPLET.exe springboard)\n\n"
           "Type \"neobox list\" to show the applets.\n");
}

/*
 * Program entry. Finds the applet that the first argument names, and
 * runs it.
 */
int main(int argc, char **argv)
{
    const struct nb_applet *a;

    if (argc < 2 || strcmp(argv[1], "-h") == 0 || strcmp(argv[1], "/?") == 0 ||
        strcmp(argv[1], "--help") == 0) {
        nb_usage();
        return argc < 2 ? 1 : 0;
    }
    a = nb_find_applet(argv[1]);
    if (a == NULL) {
        fprintf(stderr, "neobox: %s: applet not found\n", argv[1]);
        return 1;
    }
    return nb_run(a, argc - 1, argv + 1);
}
