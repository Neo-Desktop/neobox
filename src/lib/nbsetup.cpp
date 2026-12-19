/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * nbsetup.cpp - Enumerates the devices of one bus through SetupAPI.
 */
#include "nbsetup.h"

#include <stdlib.h>
#include <string.h>

#include "nbutil.h"

#define SU_DIGCF_PRESENT 0x02
#define SU_DIGCF_ALLCLASSES 0x04
#define SU_SPDRP_DEVICEDESC 0x00
#define SU_SPDRP_HARDWAREID 0x01
#define SU_SPDRP_COMPATIBLEIDS 0x02
#define SU_SPDRP_CLASS 0x07
#define SU_SPDRP_MFG 0x0B
#define SU_SPDRP_FRIENDLYNAME 0x0C
#define SU_SPDRP_LOCATION_INFORMATION 0x0D
#define SU_SPDRP_BUSNUMBER 0x15
#define SU_SPDRP_ADDRESS 0x1C

/* Layout of SP_DEVINFO_DATA. */
struct su_devinfo {
    DWORD cb;
    GUID cls;
    DWORD devinst;
    ULONG_PTR reserved;
};

typedef HANDLE(WINAPI *su_get_fn)(const GUID *, PCSTR, HWND, DWORD);
typedef BOOL(WINAPI *su_enum_fn)(HANDLE, DWORD, struct su_devinfo *);
typedef BOOL(WINAPI *su_prop_fn)(HANDLE, struct su_devinfo *, DWORD, PDWORD, PBYTE, DWORD, PDWORD);
typedef BOOL(WINAPI *su_id_fn)(HANDLE, struct su_devinfo *, PSTR, DWORD, PDWORD);
typedef BOOL(WINAPI *su_destroy_fn)(HANDLE);

/*
 * Reads a DWORD property of a device. Returns 0xFFFFFFFF if the device
 * does not have the property.
 */
static DWORD su_dword(su_prop_fn prop, HANDLE set, struct su_devinfo *di, DWORD which)
{
    DWORD v = 0;
    if (!prop(set, di, which, NULL, (PBYTE)&v, sizeof v, NULL))
        return 0xFFFFFFFF;
    return v;
}

/*
 * Reads a list property (REG_MULTI_SZ) of a device into buf, with a
 * space in place of each separator.
 */
static void su_list(su_prop_fn prop, HANDLE set, struct su_devinfo *di, DWORD which, char *buf,
                    DWORD size)
{
    DWORD got = 0, k;

    buf[0] = '\0';
    if (!prop(set, di, which, NULL, (PBYTE)buf, size - 2, &got))
        return;
    if (got > size - 2)
        got = size - 2;
    buf[got] = buf[got + 1] = '\0';
    for (k = 0; k + 1 < got; k++)
        if (buf[k] == '\0' && buf[k + 1] != '\0')
            buf[k] = ' ';
}

/*
 * Calls fn for each present device whose enumerator is "enumerator".
 */
DWORD nb_setup_enum(const char *enumerator, nb_setup_fn fn, void *ctx)
{
    su_get_fn get = (su_get_fn)(void *)nb_proc("setupapi.dll", "SetupDiGetClassDevsA");
    su_enum_fn enm = (su_enum_fn)(void *)nb_proc("setupapi.dll", "SetupDiEnumDeviceInfo");
    su_prop_fn prop =
        (su_prop_fn)(void *)nb_proc("setupapi.dll", "SetupDiGetDeviceRegistryPropertyA");
    su_id_fn id = (su_id_fn)(void *)nb_proc("setupapi.dll", "SetupDiGetDeviceInstanceIdA");
    su_destroy_fn destroy =
        (su_destroy_fn)(void *)nb_proc("setupapi.dll", "SetupDiDestroyDeviceInfoList");
    struct nb_setup_dev *dev;
    HANDLE set;
    DWORD i;

    if (get == NULL || enm == NULL || prop == NULL || id == NULL || destroy == NULL)
        return ERROR_CALL_NOT_IMPLEMENTED;
    set = get(NULL, enumerator, NULL, SU_DIGCF_ALLCLASSES | SU_DIGCF_PRESENT);
    if (set == INVALID_HANDLE_VALUE)
        return GetLastError();
    dev = (struct nb_setup_dev *)malloc(sizeof *dev);
    if (dev == NULL) {
        destroy(set);
        return ERROR_NOT_ENOUGH_MEMORY;
    }
    for (i = 0;; i++) {
        struct su_devinfo di;

        memset(&di, 0, sizeof di);
        di.cb = sizeof di;
        if (!enm(set, i, &di))
            break;
        memset(dev, 0, sizeof *dev);
        id(set, &di, dev->inst, sizeof dev->inst, NULL);
        su_list(prop, set, &di, SU_SPDRP_HARDWAREID, dev->hwid, sizeof dev->hwid);
        su_list(prop, set, &di, SU_SPDRP_COMPATIBLEIDS, dev->compat, sizeof dev->compat);
        if (!prop(set, &di, SU_SPDRP_FRIENDLYNAME, NULL, (PBYTE)dev->name, sizeof dev->name, NULL))
            prop(set, &di, SU_SPDRP_DEVICEDESC, NULL, (PBYTE)dev->name, sizeof dev->name, NULL);
        prop(set, &di, SU_SPDRP_MFG, NULL, (PBYTE)dev->mfg, sizeof dev->mfg, NULL);
        prop(set, &di, SU_SPDRP_CLASS, NULL, (PBYTE)dev->cls, sizeof dev->cls, NULL);
        prop(set, &di, SU_SPDRP_LOCATION_INFORMATION, NULL, (PBYTE)dev->location,
             sizeof dev->location, NULL);
        dev->bus = su_dword(prop, set, &di, SU_SPDRP_BUSNUMBER);
        dev->address = su_dword(prop, set, &di, SU_SPDRP_ADDRESS);
        if (!fn(dev, ctx))
            break;
    }
    free(dev);
    destroy(set);
    return ERROR_SUCCESS;
}

/*
 * Finds key in an ID and reads the hexadecimal number after it.
 */
long nb_setup_hex(const char *id, const char *key)
{
    size_t n = strlen(key);
    for (; *id != '\0'; id++) {
        if (_strnicmp(id, key, n) == 0) {
            char *end;
            long v = strtol(id + n, &end, 16);
            return end == id + n ? -1 : v;
        }
    }
    return -1;
}
