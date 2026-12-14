/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * applet.h - The applet table of neobox.
 *
 * Each applet is one tool. The dispatcher finds an applet by its name
 * and calls its entry function. src/applets.def lists the applets.
 */
#ifndef NEOBOX_APPLET_H
#define NEOBOX_APPLET_H

#include <windows.h>

/* Flags that tell on which Windows families an applet operates. */
#define NB_OS_9X 0x01 /* Windows 95, 98 and ME */
#define NB_OS_NT 0x02 /* Windows NT 3.1 and later */
#define NB_OS_ALL (NB_OS_9X | NB_OS_NT)

/*
 * Flag for an applet that opens its own window, for example taskmgr.
 * The window mode (-gui) does not apply to such an applet.
 */
#define NB_APPLET_WINDOW 0x100

/*
 * Applet entry function. It gets the arguments that follow the applet
 * name. argv[0] is the applet name. It returns the process exit code.
 */
typedef int (*nb_applet_fn)(int argc, char **argv);

/* One row of the applet table. */
struct nb_applet {
    const char *name;    /* Name that the user types, in lowercase. */
    nb_applet_fn main;   /* Entry function. */
    unsigned os;         /* NB_OS_* flags, and NB_APPLET_WINDOW. */
    const char *summary; /* One line of help text. */
};

/* The applet table. The last row has a NULL name. */
extern const struct nb_applet nb_applets[];

/*
 * Returns TRUE if the program operates on Windows 95, 98 or ME.
 * Returns FALSE if the program operates on the NT family.
 */
BOOL nb_is_win9x(void);

/* Declare the entry function of each applet in the build. */
#define NB_APPLET(name, os, summary) int nb_applet_##name(int argc, char **argv);
#include "applets.def"
#undef NB_APPLET

#endif /* NEOBOX_APPLET_H */
