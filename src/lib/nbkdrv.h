/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * nbkdrv.h - Loads the neobox kernel driver (nbkrnl.sys or
 * nbkrnl64.sys, next to neobox.exe) and opens its device. Refer to
 * drivers/nbkioctl.h for the requests.
 */
#ifndef NB_KDRV_H
#define NB_KDRV_H

#include <windows.h>
#include <winioctl.h>

#include "../../drivers/nbkioctl.h"

/* An open driver. Set to zero before nb_kdrv_open. */
struct nb_kdrv {
    HANDLE dev;      /* The open device. */
    BOOL started;    /* TRUE if nb_kdrv_open loaded the driver. */
    BOOL keep;       /* Do not unload the driver in nb_kdrv_close. */
    char path[MAX_PATH]; /* The driver file. */
};

/*
 * Writes the path of the driver file for this Windows into out
 * (MAX_PATH bytes): nbkrnl64.sys on 64-bit Windows, else nbkrnl.sys,
 * in the folder of neobox.exe.
 */
void nb_kdrv_file(char *out);

/*
 * Opens the device of the driver. Loads the driver first if it does not
 * run. Returns a Windows error, or NO_ERROR.
 */
DWORD nb_kdrv_open(struct nb_kdrv *k);

/*
 * Closes the device. Unloads the driver if nb_kdrv_open loaded it and
 * k->keep is FALSE.
 */
void nb_kdrv_close(struct nb_kdrv *k);

/*
 * Unloads the driver and deletes its service. Returns a Windows error,
 * or NO_ERROR.
 */
DWORD nb_kdrv_unload(void);

/*
 * Sends a request to the driver. *got gets the bytes of the answer.
 * Returns a Windows error, or NO_ERROR.
 */
DWORD nb_kdrv_ioctl(struct nb_kdrv *k, DWORD code, void *in, DWORD in_size, void *out,
                    DWORD out_size, DWORD *got);

/*
 * Writes an error of nb_kdrv_open to standard error, with the steps
 * that correct the usual causes.
 */
void nb_kdrv_error(const char *applet, DWORD err);

#endif
