/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * battery.cpp - The "battery" applet. Shows the power state and the
 * data of each battery.
 *
 * The functions are the same as those of BatteryInfoView.
 *
 * Usage: battery
 *
 * The power state comes from GetSystemPowerStatus. On Windows 2000 and
 * later, the applet also opens each battery device (SetupAPI) and reads
 * the name, the manufacturer, the serial number, the chemistry, the
 * capacities, the cycle count, the voltage and the charge rate.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbutil.h"

#define BT_QUERY_TAG 0x00294040UL         /* IOCTL_BATTERY_QUERY_TAG */
#define BT_QUERY_INFORMATION 0x00294044UL /* IOCTL_BATTERY_QUERY_INFORMATION */
#define BT_QUERY_STATUS 0x0029404CUL      /* IOCTL_BATTERY_QUERY_STATUS */
#define BT_DIGCF_PRESENT 0x02
#define BT_DIGCF_DEVICEINTERFACE 0x10
#define BT_UNKNOWN 0xFFFFFFFFUL

/* BATTERY_QUERY_INFORMATION. */
struct bt_query {
    ULONG tag;
    int level; /* BATTERY_QUERY_INFORMATION_LEVEL */
    LONG at_rate;
};

/* BATTERY_INFORMATION. */
struct bt_info {
    ULONG capabilities;
    UCHAR technology;
    UCHAR reserved[3];
    UCHAR chemistry[4];
    ULONG designed;
    ULONG full;
    ULONG alert1, alert2, bias;
    ULONG cycles;
};

/* BATTERY_WAIT_STATUS. */
struct bt_wait {
    ULONG tag;
    ULONG timeout;
    ULONG power_state;
    ULONG low, high;
};

/* BATTERY_STATUS. */
struct bt_status {
    ULONG power_state;
    ULONG capacity;
    ULONG voltage;
    LONG rate;
};

/* SP_DEVICE_INTERFACE_DATA. */
struct bt_ifdata {
    DWORD size;
    GUID guid;
    DWORD flags;
    ULONG_PTR reserved;
};

typedef HANDLE(WINAPI *bt_get_fn)(const GUID *, PCSTR, HWND, DWORD);
typedef BOOL(WINAPI *bt_enum_fn)(HANDLE, void *, const GUID *, DWORD, struct bt_ifdata *);
typedef BOOL(WINAPI *bt_detail_fn)(HANDLE, struct bt_ifdata *, void *, DWORD, DWORD *, void *);
typedef BOOL(WINAPI *bt_destroy_fn)(HANDLE);

/*
 * Writes a value in mWh or mV with groups, or "unknown", into buf.
 * Returns buf.
 */
static char *bt_num(ULONG v, const char *unit, char *buf)
{
    char n[32];

    if (v == BT_UNKNOWN)
        lstrcpyA(buf, "unknown");
    else
        wsprintfA(buf, "%s %s", nb_format_u64(v, n, TRUE), unit);
    return buf;
}

/*
 * Reads one string of the battery (level 4 name, 6 manufacturer, 8
 * serial number) into out (size bytes). Sets out to "" on failure.
 */
static void bt_string(HANDLE h, ULONG tag, int level, char *out, int size)
{
    struct bt_query q;
    WCHAR w[128];
    DWORD got = 0;

    out[0] = '\0';
    memset(&q, 0, sizeof q);
    q.tag = tag;
    q.level = level;
    memset(w, 0, sizeof w);
    if (DeviceIoControl(h, BT_QUERY_INFORMATION, &q, sizeof q, w, sizeof w - 2, &got, NULL))
        nb_wide_to_ansi(w, lstrlenW(w), out, size);
}

/*
 * Shows the data of the battery device path. n is the number of the
 * battery, from 1.
 */
static void bt_device(const char *path, int n)
{
    struct bt_query q;
    struct bt_info info;
    struct bt_wait wait;
    struct bt_status st;
    ULONG tag = 0, timeout = 0;
    DWORD got = 0;
    char name[128], maker[128], serial[128], chem[5], a[48], b[48];
    HANDLE h = CreateFileA(path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                           NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);

    if (h == INVALID_HANDLE_VALUE)
        return;
    if (!DeviceIoControl(h, BT_QUERY_TAG, &timeout, sizeof timeout, &tag, sizeof tag, &got,
                         NULL) ||
        tag == 0) {
        CloseHandle(h);
        return;
    }
    memset(&q, 0, sizeof q);
    q.tag = tag;
    memset(&info, 0, sizeof info);
    DeviceIoControl(h, BT_QUERY_INFORMATION, &q, sizeof q, &info, sizeof info, &got, NULL);
    bt_string(h, tag, 4, name, sizeof name);
    bt_string(h, tag, 6, maker, sizeof maker);
    bt_string(h, tag, 8, serial, sizeof serial);
    memcpy(chem, info.chemistry, 4);
    chem[4] = '\0';
    memset(&wait, 0, sizeof wait);
    wait.tag = tag;
    memset(&st, 0, sizeof st);
    st.capacity = st.voltage = BT_UNKNOWN;
    DeviceIoControl(h, BT_QUERY_STATUS, &wait, sizeof wait, &st, sizeof st, &got, NULL);
    CloseHandle(h);

    printf("\nBattery %d\n", n);
    printf("    Name:               %s\n", name);
    printf("    Manufacturer:       %s\n", maker);
    printf("    Serial number:      %s\n", serial);
    printf("    Chemistry:          %s\n", chem);
    printf("    Designed capacity:  %s\n", bt_num(info.designed, "mWh", a));
    printf("    Full capacity:      %s\n", bt_num(info.full, "mWh", a));
    if (info.designed != 0 && info.designed != BT_UNKNOWN && info.full != BT_UNKNOWN)
        printf("    Wear level:         %lu%%\n",
               info.full >= info.designed
                   ? 0UL
                   : (unsigned long)((info.designed - info.full) * 100ULL / info.designed));
    printf("    Charge cycles:      %lu\n", (unsigned long)info.cycles);
    printf("    Current capacity:   %s\n", bt_num(st.capacity, "mWh", a));
    printf("    Voltage:            %s\n", bt_num(st.voltage, "mV", b));
    if (st.rate != (LONG)0x80000000L)
        printf("    Rate:               %ld mW\n", (long)st.rate);
    printf("    State:              %s%s%s%s\n", (st.power_state & 1) != 0 ? "On line " : "",
           (st.power_state & 2) != 0 ? "Discharging " : "",
           (st.power_state & 4) != 0 ? "Charging " : "", (st.power_state & 8) != 0 ? "Critical" : "");
}

/*
 * Shows each battery device. Returns the number of devices.
 */
static int bt_devices(void)
{
    /* GUID_DEVCLASS_BATTERY. */
    static const GUID battery = {0x72631e54, 0x78a4, 0x11d0,
                                 {0xbc, 0xf7, 0x00, 0xaa, 0x00, 0xb7, 0xb3, 0x2a}};
    bt_get_fn get = (bt_get_fn)(void *)nb_proc("setupapi.dll", "SetupDiGetClassDevsA");
    bt_enum_fn enm = (bt_enum_fn)(void *)nb_proc("setupapi.dll", "SetupDiEnumDeviceInterfaces");
    bt_detail_fn detail =
        (bt_detail_fn)(void *)nb_proc("setupapi.dll", "SetupDiGetDeviceInterfaceDetailA");
    bt_destroy_fn destroy =
        (bt_destroy_fn)(void *)nb_proc("setupapi.dll", "SetupDiDestroyDeviceInfoList");
    HANDLE set;
    DWORD i;
    int n = 0;

    if (get == NULL || enm == NULL || detail == NULL || destroy == NULL)
        return 0;
    set = get(&battery, NULL, NULL, BT_DIGCF_PRESENT | BT_DIGCF_DEVICEINTERFACE);
    if (set == INVALID_HANDLE_VALUE)
        return 0;
    for (i = 0; i < 16; i++) {
        struct bt_ifdata d;
        /* SP_DEVICE_INTERFACE_DETAIL_DATA_A: DWORD cbSize, then the path. */
        union {
            DWORD size;
            char raw[4 + MAX_PATH * 2];
        } det;
        memset(&d, 0, sizeof d);
        d.size = sizeof d;
        if (!enm(set, NULL, &battery, i, &d))
            break;
        memset(&det, 0, sizeof det);
        det.size = sizeof(void *) == 8 ? 8 : 5;
        if (!detail(set, &d, &det, sizeof det, NULL, NULL))
            continue;
        bt_device(det.raw + 4, ++n);
    }
    destroy(set);
    return n;
}

/*
 * Entry function of the "battery" applet.
 */
int nb_applet_battery(int argc, char **argv)
{
    SYSTEM_POWER_STATUS ps;

    (void)argv;
    if (argc > 1) {
        fprintf(stderr, "Usage: battery\n");
        return 2;
    }
    if (!GetSystemPowerStatus(&ps)) {
        nb_win_error("battery", "GetSystemPowerStatus", GetLastError());
        return 1;
    }
    printf("Power source:     %s\n", ps.ACLineStatus == 1   ? "AC power"
                                     : ps.ACLineStatus == 0 ? "Battery"
                                                            : "Unknown");
    if (ps.BatteryFlag == 255) {
        printf("Battery:          unknown\n");
    } else if ((ps.BatteryFlag & 128) != 0) {
        printf("Battery:          none\n");
    } else {
        if (ps.BatteryLifePercent <= 100)
            printf("Charge:           %u%%\n", ps.BatteryLifePercent);
        if (ps.BatteryLifeTime != (DWORD)-1)
            printf("Time remaining:   %lu:%02lu\n", (unsigned long)(ps.BatteryLifeTime / 3600),
                   (unsigned long)(ps.BatteryLifeTime / 60 % 60));
        printf("Battery state:    %s%s%s%s\n", (ps.BatteryFlag & 8) != 0 ? "Charging " : "",
               (ps.BatteryFlag & 4) != 0 ? "Critical " : "", (ps.BatteryFlag & 2) != 0 ? "Low " : "",
               (ps.BatteryFlag & 1) != 0 ? "High" : "");
    }
    bt_devices();
    return 0;
}
