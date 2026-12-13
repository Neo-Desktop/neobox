/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * usbview.cpp - The "usbview" applet. Shows the USB devices that are
 * connected now, and the devices that were connected before.
 *
 * The functions are the same as those of USBDeview.
 *
 * Usage: usbview [-p] [-c]
 *   -p  Show only the devices that are connected now.
 *   -c  Write CSV.
 *
 * Windows keeps a registry key for each USB device that was connected:
 * Enum\USB (devices and hubs) and Enum\USBSTOR (storage). On the NT
 * family these are in HKLM\SYSTEM\CurrentControlSet, on Windows 98 and
 * ME in HKLM. The SetupAPI functions (setupapi.dll, Windows 98, 2000
 * and later) tell which devices are present now. The time of the last
 * change of the device key is about the time of the last connection.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbutil.h"

#define UV_PRESENT 0x02
#define UV_ALLCLASSES 0x04
#define UV_MAX_PRESENT 4096

/* The present device instance IDs from SetupAPI. */
struct uv_present {
    char **ids;            /* Instance IDs, for example "USB\VID_..\..". */
    unsigned count;        /* Number of IDs. */
    BOOL known;            /* FALSE if SetupAPI is not available. */
};

/* Options and state of the applet. */
struct uv_opts {
    BOOL present_only;     /* -p */
    BOOL csv;              /* -c */
    unsigned long count;   /* Devices shown. */
    struct uv_present present;
};

/* Layout of SP_DEVINFO_DATA. */
struct uv_devinfo {
    DWORD cb;              /* Size of the structure. */
    GUID cls;              /* Device class. */
    DWORD devinst;         /* Device instance handle. */
    ULONG_PTR reserved;    /* Reserved. */
};

/*
 * Writes the usage text to standard error.
 */
static void uv_usage(void)
{
    fprintf(stderr, "Usage: usbview [-p] [-c]\n"
                    "  -p  Show only the devices that are connected now.\n"
                    "  -c  Write CSV.\n");
}

/*
 * Reads the instance IDs of the present devices of one enumerator
 * ("USB" or "USBSTOR") into the list.
 */
static void uv_load_present(struct uv_present *p, const char *enumerator)
{
    typedef HANDLE(WINAPI * get_fn)(const GUID *, PCSTR, HWND, DWORD);
    typedef BOOL(WINAPI * enum_fn)(HANDLE, DWORD, struct uv_devinfo *);
    typedef BOOL(WINAPI * id_fn)(HANDLE, struct uv_devinfo *, PSTR, DWORD, PDWORD);
    typedef BOOL(WINAPI * destroy_fn)(HANDLE);
    get_fn get = (get_fn)(void *)nb_proc("setupapi.dll", "SetupDiGetClassDevsA");
    enum_fn enm = (enum_fn)(void *)nb_proc("setupapi.dll", "SetupDiEnumDeviceInfo");
    id_fn id = (id_fn)(void *)nb_proc("setupapi.dll", "SetupDiGetDeviceInstanceIdA");
    destroy_fn destroy =
        (destroy_fn)(void *)nb_proc("setupapi.dll", "SetupDiDestroyDeviceInfoList");
    struct uv_devinfo di;
    HANDLE set;
    DWORD i;

    if (get == NULL || enm == NULL || id == NULL || destroy == NULL)
        return;
    set = get(NULL, enumerator, NULL, UV_PRESENT | UV_ALLCLASSES);
    if (set == INVALID_HANDLE_VALUE)
        return;
    p->known = TRUE;
    if (p->ids == NULL)
        p->ids = (char **)nb_alloc(UV_MAX_PRESENT * sizeof *p->ids);
    for (i = 0; p->ids != NULL && p->count < UV_MAX_PRESENT; i++) {
        char buf[512];
        memset(&di, 0, sizeof di);
        di.cb = sizeof di;
        if (!enm(set, i, &di))
            break;
        if (!id(set, &di, buf, sizeof buf, NULL))
            continue;
        p->ids[p->count] = (char *)nb_alloc(strlen(buf) + 1);
        if (p->ids[p->count] == NULL)
            break;
        strcpy(p->ids[p->count++], buf);
    }
    destroy(set);
}

/*
 * Returns TRUE if the device instance ID is in the present list.
 */
static BOOL uv_is_present(const struct uv_present *p, const char *id)
{
    unsigned i;

    for (i = 0; i < p->count; i++)
        if (lstrcmpiA(p->ids[i], id) == 0)
            return TRUE;
    return FALSE;
}

/*
 * Removes the INF reference from a registry text: "@usb.inf,%x%;Name"
 * becomes "Name".
 */
static void uv_clean(char *text)
{
    char *semi = strrchr(text, ';');

    if (text[0] == '@' && semi != NULL)
        memmove(text, semi + 1, strlen(semi + 1) + 1);
}

/*
 * Reads VID_xxxx and PID_xxxx from a hardware key name such as
 * "VID_046D&PID_C52B&MI_00". Writes them into vid and pid (5 bytes).
 */
static void uv_ids(const char *hw, char *vid, char *pid)
{
    const char *v = strstr(hw, "VID_");
    const char *p = strstr(hw, "PID_");

    strcpy(vid, "");
    strcpy(pid, "");
    if (v != NULL && strlen(v) >= 8) {
        memcpy(vid, v + 4, 4);
        vid[4] = '\0';
    }
    if (p != NULL && strlen(p) >= 8) {
        memcpy(pid, p + 4, 4);
        pid[4] = '\0';
    }
}

/*
 * Writes a CSV field: in quotes, with each quote doubled.
 */
static void uv_csv(const char *text, BOOL last)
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
 * Shows the devices under one Enum key, for example
 * "SYSTEM\CurrentControlSet\Enum\USB". enumerator is "USB" or
 * "USBSTOR".
 */
static void uv_enum(struct uv_opts *o, const char *base, const char *enumerator)
{
    char hw[256], inst[256], path[768], id[600];
    DWORD i, j, len;
    HKEY hkey;

    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, base, 0, KEY_READ, &hkey) != ERROR_SUCCESS)
        return;
    for (i = 0;; i++) {
        HKEY dkey;
        len = sizeof hw;
        if (RegEnumKeyExA(hkey, i, hw, &len, NULL, NULL, NULL, NULL) != ERROR_SUCCESS)
            break;
        sprintf(path, "%s\\%s", base, hw);
        if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, path, 0, KEY_READ, &dkey) != ERROR_SUCCESS)
            continue;
        for (j = 0;; j++) {
            char key[1024], desc[256], mfg[256], name[256], service[64], cls[64];
            char vid[8], pid[8], when[32];
            FILETIME ft;
            HKEY ikey;
            BOOL present;
            const char *state;

            len = sizeof inst;
            if (RegEnumKeyExA(dkey, j, inst, &len, NULL, NULL, NULL, &ft) != ERROR_SUCCESS)
                break;
            sprintf(key, "%s\\%s", path, inst);
            sprintf(id, "%s\\%s\\%s", enumerator, hw, inst);
            present = uv_is_present(&o->present, id);
            if (o->present_only && !present)
                continue;
            /* The last write time of the instance key. */
            if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, key, 0, KEY_READ, &ikey) == ERROR_SUCCESS) {
                RegQueryInfoKeyA(ikey, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL,
                                 NULL, &ft);
                RegCloseKey(ikey);
            }
            nb_format_filetime(&ft, when);
            nb_reg_string(HKEY_LOCAL_MACHINE, key, "DeviceDesc", desc, sizeof desc, 0);
            nb_reg_string(HKEY_LOCAL_MACHINE, key, "Mfg", mfg, sizeof mfg, 0);
            nb_reg_string(HKEY_LOCAL_MACHINE, key, "FriendlyName", name, sizeof name, 0);
            nb_reg_string(HKEY_LOCAL_MACHINE, key, "Service", service, sizeof service, 0);
            nb_reg_string(HKEY_LOCAL_MACHINE, key, "Class", cls, sizeof cls, 0);
            uv_clean(desc);
            uv_clean(mfg);
            uv_clean(name);
            uv_ids(hw, vid, pid);
            state = !o->present.known ? "?" : present ? "Yes" : "No";
            o->count++;
            if (o->csv) {
                uv_csv(name[0] ? name : desc, FALSE);
                uv_csv(desc, FALSE);
                uv_csv(mfg, FALSE);
                uv_csv(cls, FALSE);
                uv_csv(service, FALSE);
                uv_csv(vid, FALSE);
                uv_csv(pid, FALSE);
                uv_csv(inst, FALSE);
                uv_csv(state, FALSE);
                uv_csv(when, FALSE);
                uv_csv(id, TRUE);
                continue;
            }
            printf("%s\n", name[0] ? name : (desc[0] ? desc : hw));
            if (name[0] && desc[0])
                printf("    Description:  %s\n", desc);
            if (mfg[0])
                printf("    Manufacturer: %s\n", mfg);
            if (vid[0])
                printf("    VID/PID:      %s / %s\n", vid, pid);
            printf("    Class:        %s%s%s\n", cls[0] ? cls : "?",
                   service[0] ? ", service " : "", service);
            printf("    Instance:     %s\n", id);
            printf("    Connected:    %s\n", state);
            printf("    Last change:  %s\n\n", when);
        }
        RegCloseKey(dkey);
    }
    RegCloseKey(hkey);
}

/*
 * Entry function of the "usbview" applet.
 */
int nb_applet_usbview(int argc, char **argv)
{
    struct uv_opts o;
    struct nb_getopt st;
    const char *root;
    char key[128];
    unsigned i;
    int c;

    memset(&o, 0, sizeof o);
    memset(&st, 0, sizeof st);
    while ((c = nb_getopt(argc, argv, "pc", &st)) != -1) {
        switch (c) {
        case 'p': o.present_only = TRUE; break;
        case 'c': o.csv = TRUE; break;
        default:
            uv_usage();
            return 2;
        }
    }
    if (st.index < argc) {
        uv_usage();
        return 2;
    }
    uv_load_present(&o.present, "USB");
    uv_load_present(&o.present, "USBSTOR");
    if (o.present_only && !o.present.known) {
        fprintf(stderr, "usbview: -p needs setupapi.dll (Windows 98, 2000 or later)\n");
        return 1;
    }
    root = nb_is_win9x() ? "Enum" : "SYSTEM\\CurrentControlSet\\Enum";
    if (o.csv)
        printf("Name,Description,Manufacturer,Class,Service,VID,PID,Serial,Connected,"
               "LastChange,InstanceID\n");
    sprintf(key, "%s\\USB", root);
    uv_enum(&o, key, "USB");
    sprintf(key, "%s\\USBSTOR", root);
    uv_enum(&o, key, "USBSTOR");
    if (!o.csv)
        printf("%lu USB devices.\n", o.count);
    for (i = 0; i < o.present.count; i++)
        nb_free(o.present.ids[i]);
    nb_free(o.present.ids);
    return 0;
}
