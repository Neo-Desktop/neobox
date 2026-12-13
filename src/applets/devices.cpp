/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * devices.cpp - The "devices" applet. Shows the devices of the computer
 * and their state, as Device Manager does.
 *
 * The functions are the same as those of DevManView (list only).
 *
 * Usage: devices [-a] [-p] [-c] [text]
 *   -a    Also show the devices that are not connected now.
 *   -p    Show only the devices with a problem (or disabled).
 *   -c    Write CSV.
 *   text  Show only the devices whose name or class contains this text.
 *
 * The applet uses SetupAPI (Windows 98, 2000 and later) and
 * CM_Get_DevNode_Status of CFGMGR32.DLL for the state. Windows 95 has
 * no SetupAPI.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbutil.h"

#define DV_DIGCF_PRESENT 0x02
#define DV_DIGCF_ALLCLASSES 0x04
#define DV_SPDRP_DEVICEDESC 0x00
#define DV_SPDRP_SERVICE 0x04
#define DV_SPDRP_CLASS 0x07
#define DV_SPDRP_MFG 0x0B
#define DV_SPDRP_FRIENDLYNAME 0x0C
#define DV_DN_HAS_PROBLEM 0x00000400
#define DV_CM_PROB_DISABLED 22

/* Layout of SP_DEVINFO_DATA. */
struct dv_devinfo {
    DWORD cb;
    GUID cls;
    DWORD devinst;
    ULONG_PTR reserved;
};

typedef HANDLE(WINAPI *dv_get_fn)(const GUID *, PCSTR, HWND, DWORD);
typedef BOOL(WINAPI *dv_enum_fn)(HANDLE, DWORD, struct dv_devinfo *);
typedef BOOL(WINAPI *dv_prop_fn)(HANDLE, struct dv_devinfo *, DWORD, PDWORD, PBYTE, DWORD, PDWORD);
typedef BOOL(WINAPI *dv_id_fn)(HANDLE, struct dv_devinfo *, PSTR, DWORD, PDWORD);
typedef BOOL(WINAPI *dv_destroy_fn)(HANDLE);
typedef DWORD(WINAPI *dv_status_fn)(PULONG, PULONG, DWORD, ULONG);

/* Options of the applet. */
struct dv_opts {
    BOOL all;           /* -a */
    BOOL problems;      /* -p */
    BOOL csv;           /* -c */
    const char *filter; /* text */
};

/*
 * Writes the usage text to standard error.
 */
static void dv_usage(void)
{
    fprintf(stderr, "Usage: devices [-a] [-p] [-c] [text]\n"
                    "  -a  Also show the devices that are not connected now.\n"
                    "  -p  Show only the devices with a problem.\n"
                    "  -c  Write CSV.\n");
}

/*
 * Returns TRUE if text contains filter, ignoring case.
 */
static BOOL dv_contains(const char *text, const char *filter)
{
    size_t n = strlen(filter);
    for (; *text != '\0'; text++)
        if (_strnicmp(text, filter, n) == 0)
            return TRUE;
    return n == 0;
}

/*
 * Writes a CSV field: in quotes, with each quote doubled.
 */
static void dv_csv(const char *text, BOOL last)
{
    putchar('"');
    for (; *text != '\0'; text++) {
        if (*text == '"')
            putchar('"');
        putchar(*text);
    }
    putchar('"');
    putchar(last ? '\n' : ',');
}

/*
 * Writes the state of a device into buf: "OK", "Disabled", "Problem N"
 * or "Not connected". Returns TRUE if the device has a problem or if
 * the user disabled it.
 */
static BOOL dv_state(dv_status_fn status, DWORD devinst, char *buf)
{
    ULONG st = 0, prob = 0;
    if (status == NULL) {
        lstrcpyA(buf, "-");
        return FALSE;
    }
    if (status(&st, &prob, devinst, 0) != 0) {
        lstrcpyA(buf, "Not connected");
        return FALSE;
    }
    if (!(st & DV_DN_HAS_PROBLEM)) {
        lstrcpyA(buf, "OK");
        return FALSE;
    }
    if (prob == DV_CM_PROB_DISABLED)
        lstrcpyA(buf, "Disabled");
    else
        sprintf(buf, "Problem %lu", (unsigned long)prob);
    return TRUE;
}

/*
 * Entry function of the "devices" applet.
 */
int nb_applet_devices(int argc, char **argv)
{
    dv_get_fn get = (dv_get_fn)(void *)nb_proc("setupapi.dll", "SetupDiGetClassDevsA");
    dv_enum_fn enm = (dv_enum_fn)(void *)nb_proc("setupapi.dll", "SetupDiEnumDeviceInfo");
    dv_prop_fn prop =
        (dv_prop_fn)(void *)nb_proc("setupapi.dll", "SetupDiGetDeviceRegistryPropertyA");
    dv_id_fn id = (dv_id_fn)(void *)nb_proc("setupapi.dll", "SetupDiGetDeviceInstanceIdA");
    dv_destroy_fn destroy =
        (dv_destroy_fn)(void *)nb_proc("setupapi.dll", "SetupDiDestroyDeviceInfoList");
    dv_status_fn status = (dv_status_fn)(void *)nb_proc("cfgmgr32.dll", "CM_Get_DevNode_Status");
    struct dv_opts o;
    struct nb_getopt st;
    HANDLE set;
    DWORD i;
    int c;
    unsigned long shown = 0;

    memset(&o, 0, sizeof o);
    memset(&st, 0, sizeof st);
    while ((c = nb_getopt(argc, argv, "apc", &st)) != -1) {
        switch (c) {
        case 'a': o.all = TRUE; break;
        case 'p': o.problems = TRUE; break;
        case 'c': o.csv = TRUE; break;
        default:
            dv_usage();
            return 2;
        }
    }
    if (argc - st.index > 1) {
        dv_usage();
        return 2;
    }
    if (st.index < argc)
        o.filter = argv[st.index];
    if (get == NULL || enm == NULL || prop == NULL || id == NULL || destroy == NULL) {
        fprintf(stderr, "devices: this Windows has no SetupAPI (Windows 98, 2000 or later)\n");
        return 1;
    }
    set = get(NULL, NULL, NULL, DV_DIGCF_ALLCLASSES | (o.all ? 0 : DV_DIGCF_PRESENT));
    if (set == INVALID_HANDLE_VALUE) {
        nb_win_error("devices", "cannot read the device list", GetLastError());
        return 1;
    }
    if (o.csv)
        printf("Name,Class,Manufacturer,Service,State,Instance ID\n");
    for (i = 0;; i++) {
        struct dv_devinfo di;
        char name[256], cls[128], mfg[256], svc[128], state[32], inst[512];
        BOOL problem;

        memset(&di, 0, sizeof di);
        di.cb = sizeof di;
        if (!enm(set, i, &di))
            break;
        name[0] = cls[0] = mfg[0] = svc[0] = inst[0] = '\0';
        if (!prop(set, &di, DV_SPDRP_FRIENDLYNAME, NULL, (PBYTE)name, sizeof name, NULL))
            prop(set, &di, DV_SPDRP_DEVICEDESC, NULL, (PBYTE)name, sizeof name, NULL);
        prop(set, &di, DV_SPDRP_CLASS, NULL, (PBYTE)cls, sizeof cls, NULL);
        prop(set, &di, DV_SPDRP_MFG, NULL, (PBYTE)mfg, sizeof mfg, NULL);
        prop(set, &di, DV_SPDRP_SERVICE, NULL, (PBYTE)svc, sizeof svc, NULL);
        id(set, &di, inst, sizeof inst, NULL);
        problem = dv_state(status, di.devinst, state);
        if (o.problems && !problem)
            continue;
        if (o.filter != NULL && !dv_contains(name, o.filter) && !dv_contains(cls, o.filter))
            continue;
        shown++;
        if (o.csv) {
            dv_csv(name, FALSE);
            dv_csv(cls, FALSE);
            dv_csv(mfg, FALSE);
            dv_csv(svc, FALSE);
            dv_csv(state, FALSE);
            dv_csv(inst, TRUE);
        } else {
            printf("%s\n", name[0] ? name : inst);
            printf("  Class: %-20s State: %s\n", cls[0] ? cls : "-", state);
            if (mfg[0] || svc[0])
                printf("  Manufacturer: %s%s%s\n", mfg[0] ? mfg : "-", svc[0] ? "  Driver: " : "",
                       svc);
            printf("  %s\n", inst);
        }
    }
    destroy(set);
    if (!o.csv)
        printf("\n%lu devices.\n", shown);
    return 0;
}
