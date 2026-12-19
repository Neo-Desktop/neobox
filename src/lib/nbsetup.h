/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * nbsetup.h - Enumerates the devices of one bus (for example "USB" or
 * "PCI") through SetupAPI. SETUPAPI.DLL loads at run time.
 */
#ifndef NB_SETUP_H
#define NB_SETUP_H

#include <windows.h>

/* The data of one device. Empty strings mean "not known". */
struct nb_setup_dev {
    char inst[512];     /* Instance ID, for example "USB\VID_046D&PID_C52B\5&1A". */
    char hwid[512];     /* Hardware IDs, with a space between each two. */
    char compat[512];   /* Compatible IDs, with a space between each two. */
    char name[256];     /* Friendly name, else the description. */
    char mfg[256];      /* Manufacturer. */
    char cls[128];      /* Setup class, for example "USB" or "Display". */
    char location[256]; /* Location text, for example "PCI bus 0, device 2, function 0". */
    DWORD bus, address; /* Bus number and address, or 0xFFFFFFFF. */
};

/* Called for each device. Return FALSE to stop. */
typedef BOOL (*nb_setup_fn)(const struct nb_setup_dev *dev, void *ctx);

/*
 * Calls fn for each present device whose enumerator is "enumerator".
 * Returns ERROR_SUCCESS, ERROR_CALL_NOT_IMPLEMENTED if this Windows has
 * no SetupAPI, or the error of SetupDiGetClassDevs.
 */
DWORD nb_setup_enum(const char *enumerator, nb_setup_fn fn, void *ctx);

/*
 * Finds "key" (for example "VID_") in an ID and reads the hexadecimal
 * number after it. Returns -1 if the ID does not contain key.
 */
long nb_setup_hex(const char *id, const char *key);

#endif
