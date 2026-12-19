/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * nbkdrv.cpp - Loads the neobox kernel driver and opens its device.
 */
#include "nbkdrv.h"

#include <stdio.h>
#include <string.h>

#include "nbutil.h"

/*
 * Writes the path of the driver file for this Windows into out.
 */
void nb_kdrv_file(char *out)
{
    char *slash;

    GetModuleFileNameA(NULL, out, MAX_PATH);
    slash = strrchr(out, '\\');
    if (slash != NULL)
        slash[1] = '\0';
    else
        out[0] = '\0';
    lstrcatA(out, nb_is_64bit_os() ? "nbkrnl64.sys" : "nbkrnl.sys");
}

/*
 * Opens the device. Returns INVALID_HANDLE_VALUE if the driver does not
 * run.
 */
static HANDLE kd_open_device(void)
{
    return CreateFileA(NBK_WIN32_NAME, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING,
                       FILE_ATTRIBUTE_NORMAL, NULL);
}

/*
 * Makes or updates the service of the driver and starts it. Returns a
 * Windows error, or NO_ERROR.
 */
static DWORD kd_start(const char *path)
{
    SC_HANDLE scm, svc;
    DWORD err = NO_ERROR;

    scm = OpenSCManagerA(NULL, NULL, SC_MANAGER_ALL_ACCESS);
    if (scm == NULL)
        return GetLastError();
    svc = CreateServiceA(scm, NBK_SERVICE, "neobox kernel driver", SERVICE_ALL_ACCESS,
                         SERVICE_KERNEL_DRIVER, SERVICE_DEMAND_START, SERVICE_ERROR_NORMAL, path,
                         NULL, NULL, NULL, NULL, NULL);
    if (svc == NULL && GetLastError() == ERROR_SERVICE_EXISTS) {
        svc = OpenServiceA(scm, NBK_SERVICE, SERVICE_ALL_ACCESS);
        if (svc != NULL)
            ChangeServiceConfigA(svc, SERVICE_KERNEL_DRIVER, SERVICE_DEMAND_START,
                                 SERVICE_ERROR_NORMAL, path, NULL, NULL, NULL, NULL, NULL, NULL);
    }
    if (svc == NULL) {
        err = GetLastError();
        CloseServiceHandle(scm);
        return err;
    }
    if (!StartServiceA(svc, 0, NULL)) {
        err = GetLastError();
        if (err == ERROR_SERVICE_ALREADY_RUNNING)
            err = NO_ERROR;
        else
            DeleteService(svc);
    }
    CloseServiceHandle(svc);
    CloseServiceHandle(scm);
    return err;
}

/*
 * Opens the device of the driver. Loads the driver first if it does
 * not run.
 */
DWORD nb_kdrv_open(struct nb_kdrv *k)
{
    DWORD err;

    k->dev = INVALID_HANDLE_VALUE;
    k->started = FALSE;
    nb_kdrv_file(k->path);
    /* The driver needs Windows 2000 or later. */
    if (!nb_nt_at_least(5, 0))
        return ERROR_NOT_SUPPORTED;
    /* The device checks this privilege at each open. */
    nb_enable_privilege("SeLoadDriverPrivilege");
    k->dev = kd_open_device();
    if (k->dev != INVALID_HANDLE_VALUE)
        return NO_ERROR;
    if (GetFileAttributesA(k->path) == INVALID_FILE_ATTRIBUTES)
        return ERROR_FILE_NOT_FOUND;
    err = kd_start(k->path);
    if (err != NO_ERROR)
        return err;
    k->started = TRUE;
    k->dev = kd_open_device();
    if (k->dev == INVALID_HANDLE_VALUE) {
        err = GetLastError();
        nb_kdrv_unload();
        k->started = FALSE;
        return err;
    }
    return NO_ERROR;
}

/*
 * Unloads the driver and deletes its service.
 */
DWORD nb_kdrv_unload(void)
{
    SC_HANDLE scm, svc;
    SERVICE_STATUS ss;
    DWORD err = NO_ERROR;

    scm = OpenSCManagerA(NULL, NULL, SC_MANAGER_ALL_ACCESS);
    if (scm == NULL)
        return GetLastError();
    svc = OpenServiceA(scm, NBK_SERVICE, SERVICE_ALL_ACCESS);
    if (svc == NULL) {
        err = GetLastError();
        CloseServiceHandle(scm);
        return err;
    }
    if (!ControlService(svc, SERVICE_CONTROL_STOP, &ss) &&
        GetLastError() != ERROR_SERVICE_NOT_ACTIVE)
        err = GetLastError();
    if (!DeleteService(svc) && err == NO_ERROR && GetLastError() != ERROR_SERVICE_MARKED_FOR_DELETE)
        err = GetLastError();
    CloseServiceHandle(svc);
    CloseServiceHandle(scm);
    return err;
}

/*
 * Closes the device, and unloads the driver if this program loaded it.
 */
void nb_kdrv_close(struct nb_kdrv *k)
{
    if (k->dev != INVALID_HANDLE_VALUE && k->dev != NULL)
        CloseHandle(k->dev);
    k->dev = INVALID_HANDLE_VALUE;
    if (k->started && !k->keep)
        nb_kdrv_unload();
    k->started = FALSE;
}

/*
 * Sends a request to the driver.
 */
DWORD nb_kdrv_ioctl(struct nb_kdrv *k, DWORD code, void *in, DWORD in_size, void *out,
                    DWORD out_size, DWORD *got)
{
    DWORD n = 0;

    if (!DeviceIoControl(k->dev, code, in, in_size, out, out_size, &n, NULL))
        return GetLastError();
    if (got != NULL)
        *got = n;
    return NO_ERROR;
}

/*
 * Writes an error of nb_kdrv_open and the steps that correct it.
 */
void nb_kdrv_error(const char *applet, DWORD err)
{
    char file[MAX_PATH];

    nb_kdrv_file(file);
    switch (err) {
    case ERROR_NOT_SUPPORTED:
        fprintf(stderr, "%s: the neobox driver needs Windows 2000 or later (NT family)\n", applet);
        break;
    case ERROR_FILE_NOT_FOUND:
        fprintf(stderr, "%s: the driver file %s is missing; put it next to neobox.exe\n", applet,
                file);
        break;
    case ERROR_ACCESS_DENIED:
    case ERROR_PRIVILEGE_NOT_HELD:
        fprintf(stderr, "%s: the neobox driver needs an administrator\n", applet);
        break;
    case 577:  /* ERROR_INVALID_IMAGE_HASH */
    case 1275: /* ERROR_DRIVER_BLOCKED */
        fprintf(stderr,
                "%s: Windows refuses the signature of the driver. This build is test-signed:\n"
                "  1. Run \"neobox kdriver -t nbkrnl-test.cer\" as an administrator.\n"
                "  2. On 64-bit Windows Vista and later, turn Secure Boot off, then run\n"
                "     \"bcdedit /set testsigning on\" and restart.\n"
                "Or use a build with a Microsoft signature.\n",
                applet);
        break;
    default:
        nb_win_error(applet, "cannot load the neobox driver", err);
        break;
    }
}
