/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * aria2c.cpp - The "aria2c" applet. Gets files over HTTP, HTTPS and FTP with
 * the options and the output of aria2c. The engine is in src/lib/nbdl.cpp.
 */
#include "../applet.h"
#include "../lib/nbdl.h"

/*
 * Entry function of the "aria2c" applet.
 */
int nb_applet_aria2c(int argc, char **argv)
{
    return nb_dl_main(argc, argv, NB_DL_ARIA2);
}
