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
#include <stdlib.h>
#include <string.h>
#include <windows.h>

#include "applet.h"
#ifdef NB_WITH_GUI
#include "gui/nbgui.h"
#endif

/* The window mode options (refer to docs/gui.md). */
#define NB_GUI_NONE 0     /* Console mode. */
#define NB_GUI_START 1    /* -gui: start a new process for the window. */
#define NB_GUI_RUN 2      /* --gui-run: open the window in this process. */
#define NB_GUI_SELFTEST 3 /* --gui-selftest: run one time, then close. */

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
    printf("neobox " NEOBOX_VERSION " - a multi-call toolbox for Windows 95 to Windows 11\n\n"
           "Usage: neobox APPLET [ARGUMENTS]\n"
           "   or: APPLET [ARGUMENTS]  (with the APPLET.exe springboard)\n"
           "   or: neobox APPLET -gui [ARGUMENTS]  (show the output in a window)\n\n"
           "Type \"neobox list\" to show the applets.\n"
           "Type \"neobox --version\" to show the version.\n");
}

/*
 * Finds the window mode options in the arguments of an applet and
 * removes them. argv[0] is the applet name. Returns NB_GUI_NONE or the
 * mode that the options select. Changes *argc.
 */
static int nb_gui_option(int *argc, char **argv)
{
    int mode = NB_GUI_NONE, i, j;

    for (i = 1, j = 1; i < *argc; i++) {
        const char *a = argv[i];
        if (_stricmp(a, "-gui") == 0 || _stricmp(a, "/gui") == 0) {
            if (mode == NB_GUI_NONE)
                mode = NB_GUI_START;
        } else if (strcmp(a, "--gui-run") == 0) {
            mode = NB_GUI_RUN;
        } else if (strcmp(a, "--gui-selftest") == 0) {
            mode = NB_GUI_SELFTEST;
        } else {
            argv[j++] = argv[i];
        }
    }
    *argc = j;
    argv[j] = NULL;
    return mode;
}

#ifdef NB_WITH_GUI
/*
 * Adds one argument to a command line, in double quotes if it contains
 * a space, a tab or a quote, or if it is empty. Returns the new end of
 * the command line. The buffer must have space for 2 * strlen(arg) + 4
 * more characters.
 */
static char *nb_add_arg(char *out, const char *arg)
{
    int slashes = 0;

    *out++ = ' ';
    if (*arg != '\0' && strpbrk(arg, " \t\"") == NULL) {
        while (*arg != '\0')
            *out++ = *arg++;
        return out;
    }
    *out++ = '"';
    for (; *arg != '\0'; arg++) {
        if (*arg == '\\') {
            slashes++;
        } else if (*arg == '"') {
            while (slashes-- > 0)
                *out++ = '\\';
            *out++ = '\\';
            slashes = 0;
        } else {
            slashes = 0;
        }
        *out++ = *arg;
    }
    while (slashes-- > 0)
        *out++ = '\\';
    *out++ = '"';
    return out;
}

/*
 * Starts "neobox.exe APPLET --gui-run ARGUMENTS" as a new process
 * without a console, and does not wait for it. The console (for example
 * cmd.exe) is then free at once. argv[0] is the applet name. Returns 0
 * on success and 127 on failure.
 */
static int nb_gui_start(int argc, char **argv)
{
    char exe[MAX_PATH];
    char *cmd, *p;
    size_t size;
    int i;
    STARTUPINFOA si;
    PROCESS_INFORMATION pi;

    if (GetModuleFileNameA(NULL, exe, sizeof exe) == 0)
        return 127;
    size = 2 * strlen(exe) + 64;
    for (i = 0; i < argc; i++)
        size += 2 * strlen(argv[i]) + 4;
    cmd = (char *)malloc(size);
    if (cmd == NULL)
        return 127;
    p = nb_add_arg(cmd, exe);
    p = nb_add_arg(p, argv[0]);
    p = nb_add_arg(p, "--gui-run");
    for (i = 1; i < argc; i++)
        p = nb_add_arg(p, argv[i]);
    *p = '\0';

    ZeroMemory(&si, sizeof si);
    si.cb = sizeof si;
    ZeroMemory(&pi, sizeof pi);
    /* cmd + 1: nb_add_arg puts a space before each argument. */
    if (!CreateProcessA(exe, cmd + 1, NULL, NULL, FALSE, DETACHED_PROCESS, NULL, NULL, &si,
                        &pi)) {
        fprintf(stderr, "neobox: cannot start the window\n");
        free(cmd);
        return 127;
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    free(cmd);
    return 0;
}
#endif

/*
 * Runs an applet in the window mode (refer to docs/gui.md). An applet
 * with its own window runs as usual. Returns the exit code.
 */
static int nb_run_gui(const struct nb_applet *a, int mode, int argc, char **argv)
{
    if (a->os & NB_APPLET_WINDOW)
        return nb_run(a, argc, argv);
#ifdef NB_WITH_GUI
    {
        unsigned family = nb_is_win9x() ? NB_OS_9X : NB_OS_NT;
        if ((a->os & family) == 0)
            return nb_run(a, argc, argv);
    }
    if (mode == NB_GUI_START)
        return nb_gui_start(argc, argv);
    return nb_gui_main(a, argc, argv, mode == NB_GUI_SELFTEST);
#else
    (void)mode;
    fprintf(stderr, "neobox: %s: this build has no window mode (build with NEOBOX_GUI=ON)\n",
            a->name);
    return 1;
#endif
}

/*
 * Program entry. Finds the applet that the first argument names, and
 * runs it. The option -gui shows the output in a window.
 */
int main(int argc, char **argv)
{
    const struct nb_applet *a;
    int mode;

    if (argc < 2 || strcmp(argv[1], "-h") == 0 || strcmp(argv[1], "/?") == 0 ||
        strcmp(argv[1], "--help") == 0) {
        nb_usage();
        return argc < 2 ? 1 : 0;
    }
    if (strcmp(argv[1], "--version") == 0) {
        printf("neobox %s\n", NEOBOX_VERSION);
        return 0;
    }
    a = nb_find_applet(argv[1]);
    if (a == NULL) {
        fprintf(stderr, "neobox: %s: applet not found\n", argv[1]);
        return 1;
    }
    argc--;
    argv++;
    mode = nb_gui_option(&argc, argv);
    if (mode != NB_GUI_NONE)
        return nb_run_gui(a, mode, argc, argv);
    return nb_run(a, argc, argv);
}
