/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * neobox.c - The multi-call dispatcher of neobox.
 *
 * neobox finds the applet to run in one of two ways:
 *   1. From the name of the program file. If the file is "uptime.exe",
 *      neobox runs the "uptime" applet.
 *   2. From the first argument. "neobox uptime" runs the "uptime" applet.
 *
 * This file uses only ANSI ("A") Windows functions, so that it operates
 * on Windows 95 and later.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "applet.h"

/* The applet table. Keep the rows in alphabetical order. */
const struct nb_applet nb_applets[] = {
    {"list", nb_applet_list, NB_OS_ALL, "Show the applets in this program"},
    {"uptime", nb_applet_uptime, NB_OS_ALL, "Show the time since Windows started"},
    {"ver", nb_applet_ver, NB_OS_ALL, "Show the Windows version"},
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
 * Copies the base name of a path into buf, without the directory and
 * without the ".exe" extension, in lowercase. size is the size of buf.
 */
static void nb_base_name(const char *path, char *buf, size_t size)
{
    const char *start = path;
    const char *p;
    size_t len;
    size_t i;

    for (p = path; *p != '\0'; p++) {
        if (*p == '\\' || *p == '/' || *p == ':')
            start = p + 1;
    }
    len = strlen(start);
    if (len >= 4 && _stricmp(start + len - 4, ".exe") == 0)
        len -= 4;
    if (len >= size)
        len = size - 1;
    for (i = 0; i < len; i++) {
        char c = start[i];
        buf[i] = (c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a') : c;
    }
    buf[len] = '\0';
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
           "   or: APPLET [ARGUMENTS]  (with neobox.exe copied to APPLET.exe)\n\n"
           "Type \"neobox list\" to show the applets.\n");
}

/*
 * Program entry. Finds the applet from the program name or from the
 * first argument, and runs it.
 */
int main(int argc, char **argv)
{
    char self[MAX_PATH];
    const struct nb_applet *a;

    nb_base_name(argc > 0 ? argv[0] : "neobox", self, sizeof self);

    /* Mode 1: the program file has the name of an applet. */
    a = nb_find_applet(self);
    if (a != NULL)
        return nb_run(a, argc, argv);

    /* Mode 2: the first argument is the name of an applet. */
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
