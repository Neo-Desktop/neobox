/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * wget.cpp - The "wget" applet. Gets files over HTTP, HTTPS and FTP with
 * the options and the output of wget. The engine is in src/lib/nbdl.cpp.
 */
#include "../applet.h"
#include "../lib/nbdl.h"

/*
 * Entry function of the "wget" applet.
 */
int nb_applet_wget(int argc, char **argv)
{
    return nb_dl_main(argc, argv, NB_DL_WGET);
}
