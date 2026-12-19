/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * nbdl.h - The download engine of the "wget" and "aria2c" applets:
 * HTTP, HTTPS and FTP with WinInet, resume, several connections for
 * one file, several files at the same time, and checksums.
 */
#ifndef NB_DL_H
#define NB_DL_H

#define NB_DL_WGET 0   /* Options and output like wget. */
#define NB_DL_ARIA2 1  /* Options and output like aria2c. */

/*
 * Runs the downloader with the command line of an applet. style is
 * NB_DL_WGET or NB_DL_ARIA2. Returns the exit code: 0 for success, 1
 * for a checksum or other error, 2 for incorrect options, 3 for a file
 * error. 4 is a network error and 8 an error answer from the server.
 */
int nb_dl_main(int argc, char **argv, int style);

#endif
