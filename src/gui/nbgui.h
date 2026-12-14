/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * nbgui.h - The window mode of neobox.
 *
 * In the window mode, an applet shows its output in a window, not in a
 * console. The window runs "neobox.exe APPLET OPTIONS" as a child
 * process and reads its output through a pipe. An applet with CSV
 * output (-c) shows a list with columns. Other applets show text.
 *
 * The build includes this mode only if NEOBOX_GUI is ON (refer to
 * docs/building.md). The window uses clang-retro MFC.
 */
#ifndef NEOBOX_NBGUI_H
#define NEOBOX_NBGUI_H

#include "applet.h"

/*
 * Opens the window of the applet a and runs the message loop until the
 * user closes the window.
 *
 * argc and argv are the arguments of the applet (argv[0] is the applet
 * name). The other arguments are the start options in the window.
 *
 * If selftest is TRUE, the window runs the applet one time, writes a
 * summary line to standard output and closes. This is for the tests.
 *
 * Returns 0 on success. In the self test, returns 3 if the applet
 * gave no output, and 4 if the applet did not stop in time.
 */
int nb_gui_main(const struct nb_applet *a, int argc, char **argv, BOOL selftest);

#endif /* NEOBOX_NBGUI_H */
