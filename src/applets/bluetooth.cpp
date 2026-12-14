/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * bluetooth.cpp - The "bluetooth" applet. Shows the Bluetooth radios of
 * this computer and the Bluetooth devices that Windows knows: the name,
 * the address, the device class, and the connected and paired state.
 *
 * The functions are the same as those of BluetoothView (without the
 * background monitor).
 *
 * Usage: bluetooth [-s] [-t seconds] [-c]
 *   -s  Also search for devices that are in range now. This takes
 *       some seconds.
 *   -t  The search time in seconds, 2 to 60. The default is 10.
 *   -c  Write CSV (devices only).
 *
 * The applet uses the Microsoft Bluetooth stack: BluetoothApis.dll, or
 * bthprops.cpl on Windows XP SP2 to Windows 7. Other stacks, for
 * example Widcomm, are not supported.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>
#include <bluetoothapis.h>

#include "../applet.h"
#include "../lib/nbutil.h"

/* The Bluetooth functions. The applet loads them at run time. */
static struct {
    HBLUETOOTH_RADIO_FIND(WINAPI *FindFirstRadio)(const BLUETOOTH_FIND_RADIO_PARAMS *,
                                                  HANDLE *);
    BOOL(WINAPI *FindNextRadio)(HBLUETOOTH_RADIO_FIND, HANDLE *);
    BOOL(WINAPI *FindRadioClose)(HBLUETOOTH_RADIO_FIND);
    DWORD(WINAPI *GetRadioInfo)(HANDLE, PBLUETOOTH_RADIO_INFO);
    HBLUETOOTH_DEVICE_FIND(WINAPI *FindFirstDevice)(const BLUETOOTH_DEVICE_SEARCH_PARAMS *,
                                                    BLUETOOTH_DEVICE_INFO *);
    BOOL(WINAPI *FindNextDevice)(HBLUETOOTH_DEVICE_FIND, BLUETOOTH_DEVICE_INFO *);
    BOOL(WINAPI *FindDeviceClose)(HBLUETOOTH_DEVICE_FIND);
} bt;

/*
 * Loads the Bluetooth functions from the DLL dll into bt. Returns TRUE
 * if all are present.
 */
static BOOL bt_load_from(const char *dll)
{
    bt.FindFirstRadio = (decltype(bt.FindFirstRadio))(void *)nb_proc(dll, "BluetoothFindFirstRadio");
    bt.FindNextRadio = (decltype(bt.FindNextRadio))(void *)nb_proc(dll, "BluetoothFindNextRadio");
    bt.FindRadioClose = (decltype(bt.FindRadioClose))(void *)nb_proc(dll, "BluetoothFindRadioClose");
    bt.GetRadioInfo = (decltype(bt.GetRadioInfo))(void *)nb_proc(dll, "BluetoothGetRadioInfo");
    bt.FindFirstDevice =
        (decltype(bt.FindFirstDevice))(void *)nb_proc(dll, "BluetoothFindFirstDevice");
    bt.FindNextDevice = (decltype(bt.FindNextDevice))(void *)nb_proc(dll, "BluetoothFindNextDevice");
    bt.FindDeviceClose =
        (decltype(bt.FindDeviceClose))(void *)nb_proc(dll, "BluetoothFindDeviceClose");
    return bt.FindFirstRadio != NULL && bt.FindNextRadio != NULL && bt.FindRadioClose != NULL &&
           bt.GetRadioInfo != NULL && bt.FindFirstDevice != NULL && bt.FindNextDevice != NULL &&
           bt.FindDeviceClose != NULL;
}

/*
 * Converts a wide name of at most BLUETOOTH_MAX_NAME_SIZE characters
 * into ANSI text in buf (size bytes).
 */
static void bt_name(const WCHAR *w, char *buf, int size)
{
    int n = 0;

    while (n < BLUETOOTH_MAX_NAME_SIZE && w[n] != 0)
        n++;
    nb_wide_to_ansi(w, n, buf, size);
}

/*
 * Writes a Bluetooth address as "AA:BB:CC:DD:EE:FF" into buf.
 */
static void bt_address(const BLUETOOTH_ADDRESS *a, char *buf)
{
    sprintf(buf, "%02X:%02X:%02X:%02X:%02X:%02X", a->rgBytes[5], a->rgBytes[4], a->rgBytes[3],
            a->rgBytes[2], a->rgBytes[1], a->rgBytes[0]);
}

/*
 * Returns the name of the major device class in a class of device
 * value, for example "Phone" or "Audio/Video".
 */
static const char *bt_major_class(ULONG cod)
{
    static const char *const names[] = {"Miscellaneous", "Computer",    "Phone",
                                        "Network",       "Audio/Video", "Peripheral",
                                        "Imaging",       "Wearable",    "Toy",
                                        "Health"};
    ULONG major = (cod >> 8) & 0x1F;

    if (major < sizeof names / sizeof names[0])
        return names[major];
    return major == 0x1F ? "Uncategorized" : "?";
}

/*
 * Writes a SYSTEMTIME (UTC) as local time into buf (32 bytes). A zero
 * time gives an empty string.
 */
static void bt_time(const SYSTEMTIME *st, char *buf)
{
    FILETIME ft;

    buf[0] = '\0';
    if (st->wYear == 0 || !SystemTimeToFileTime(st, &ft))
        return;
    nb_format_filetime(&ft, buf);
}

/*
 * Shows the Bluetooth radios of this computer. Returns the number of
 * radios.
 */
static int bt_radios(BOOL csv)
{
    BLUETOOTH_FIND_RADIO_PARAMS p;
    HBLUETOOTH_RADIO_FIND f;
    HANDLE radio;
    int count = 0;

    memset(&p, 0, sizeof p);
    p.dwSize = sizeof p;
    f = bt.FindFirstRadio(&p, &radio);
    if (f == NULL)
        return 0;
    do {
        BLUETOOTH_RADIO_INFO info;
        char name[256], addr[24];

        memset(&info, 0, sizeof info);
        info.dwSize = sizeof info;
        if (bt.GetRadioInfo(radio, &info) == ERROR_SUCCESS && !csv) {
            bt_name(info.szName, name, sizeof name);
            bt_address(&info.address, addr);
            printf("Radio: %s  %s  (manufacturer %u, subversion %u)\n", name, addr,
                   info.manufacturer, info.lmpSubversion);
        }
        CloseHandle(radio);
        count++;
    } while (bt.FindNextRadio(f, &radio));
    bt.FindRadioClose(f);
    return count;
}

/*
 * Shows the devices. If search is TRUE, also asks the radios for the
 * devices in range, for timeout seconds. Returns the number of devices.
 */
static int bt_devices(BOOL search, unsigned long timeout, BOOL csv)
{
    BLUETOOTH_DEVICE_SEARCH_PARAMS p;
    BLUETOOTH_DEVICE_INFO info;
    HBLUETOOTH_DEVICE_FIND f;
    int count = 0;

    memset(&p, 0, sizeof p);
    p.dwSize = sizeof p;
    p.fReturnAuthenticated = TRUE;
    p.fReturnRemembered = TRUE;
    p.fReturnConnected = TRUE;
    p.fReturnUnknown = search;
    p.fIssueInquiry = search;
    /* The unit of the time-out is 1.28 seconds. */
    p.cTimeoutMultiplier = (UCHAR)((timeout * 100 + 127) / 128);
    memset(&info, 0, sizeof info);
    info.dwSize = sizeof info;
    if (search && !csv)
        fprintf(stderr, "Searching for %lu seconds...\n", timeout);
    f = bt.FindFirstDevice(&p, &info);
    if (csv)
        printf("\"Name\",\"Address\",\"Class\",\"Connected\",\"Paired\",\"Remembered\","
               "\"Last Seen\",\"Last Used\"\n");
    else
        printf("\n%-28s %-17s %-13s %-4s %-6s %-19s\n", "Name", "Address", "Class", "Conn",
               "Paired", "Last Seen");
    if (f == NULL)
        return 0;
    do {
        char name[256], addr[24], seen[32], used[32];
        const char *cls = bt_major_class(info.ulClassofDevice);

        bt_name(info.szName, name, sizeof name);
        bt_address(&info.Address, addr);
        bt_time(&info.stLastSeen, seen);
        bt_time(&info.stLastUsed, used);
        if (csv) {
            nb_csv_field(name, FALSE);
            nb_csv_field(addr, FALSE);
            nb_csv_field(cls, FALSE);
            nb_csv_field(info.fConnected ? "yes" : "no", FALSE);
            nb_csv_field(info.fAuthenticated ? "yes" : "no", FALSE);
            nb_csv_field(info.fRemembered ? "yes" : "no", FALSE);
            nb_csv_field(seen, FALSE);
            nb_csv_field(used, TRUE);
        } else {
            printf("%-28.28s %-17s %-13s %-4s %-6s %-19s\n", name, addr, cls,
                   info.fConnected ? "yes" : "no", info.fAuthenticated ? "yes" : "no", seen);
        }
        count++;
        memset(&info, 0, sizeof info);
        info.dwSize = sizeof info;
    } while (bt.FindNextDevice(f, &info));
    bt.FindDeviceClose(f);
    return count;
}

/*
 * Entry function of the "bluetooth" applet.
 */
int nb_applet_bluetooth(int argc, char **argv)
{
    struct nb_getopt go;
    BOOL csv = FALSE, search = FALSE, bad = FALSE;
    unsigned long timeout = 10, n;
    int c, devices;

    memset(&go, 0, sizeof go);
    while ((c = nb_getopt(argc, argv, "st:c", &go)) != -1) {
        if (c == 's')
            search = TRUE;
        else if (c == 't' && nb_parse_ulong(go.arg, &n) && n >= 2 && n <= 60)
            timeout = n;
        else if (c == 'c')
            csv = TRUE;
        else
            bad = TRUE;
    }
    if (bad || go.index < argc) {
        fprintf(stderr, "Usage: bluetooth [-s] [-t seconds] [-c]\n"
                        "  -s  Also search for devices in range.\n"
                        "  -t  The search time in seconds, 2 to 60 (default 10).\n"
                        "  -c  Write CSV.\n");
        return 2;
    }
    if (!bt_load_from("BluetoothApis.dll") && !bt_load_from("bthprops.cpl")) {
        fprintf(stderr, "bluetooth: this Windows has no Microsoft Bluetooth stack\n");
        return 1;
    }
    if (bt_radios(csv) == 0) {
        fprintf(stderr, "bluetooth: this computer has no Bluetooth radio, "
                        "or the radio is off\n");
        return 1;
    }
    devices = bt_devices(search, timeout, csv);
    if (!csv)
        printf("\n%d devices.\n", devices);
    return 0;
}
