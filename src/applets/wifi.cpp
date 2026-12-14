/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * wifi.cpp - The "wifi" applet. Shows the wireless networks that the
 * Wi-Fi adapters can see.
 *
 * The functions are the same as those of WifiInfoView.
 *
 * Usage: wifi [-s] [-c]
 *   -s  Start a new scan first and wait 4 seconds.
 *   -c  Write CSV.
 *
 * For each access point, the applet shows the network name (SSID), the
 * MAC address (BSSID), the signal strength, the channel, the band and
 * the PHY type. The data comes from the Native Wi-Fi API (wlanapi.dll,
 * Windows Vista and later, and Windows XP SP3 with the Wireless LAN
 * API update).
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbutil.h"

/* WLAN_INTERFACE_INFO. */
struct wf_if {
    GUID guid;
    WCHAR description[256];
    int state;
};

/* WLAN_INTERFACE_INFO_LIST. */
struct wf_if_list {
    DWORD count;
    DWORD index;
    struct wf_if items[1];
};

/* WLAN_BSS_ENTRY. */
struct wf_bss {
    ULONG ssid_length;
    UCHAR ssid[32];
    ULONG phy_id;
    UCHAR bssid[6];
    int bss_type;
    int phy_type;
    LONG rssi;
    ULONG quality;
    BOOLEAN in_reg_domain;
    USHORT beacon_period;
    ULONGLONG timestamp;
    ULONGLONG host_timestamp;
    USHORT capability;
    ULONG center_khz;
    ULONG rate_count;
    USHORT rates[126];
    ULONG ie_offset;
    ULONG ie_size;
};

/* WLAN_BSS_LIST. */
struct wf_bss_list {
    DWORD total_size;
    DWORD count;
    struct wf_bss items[1];
};

typedef DWORD(WINAPI *wf_open_fn)(DWORD, void *, DWORD *, HANDLE *);
typedef DWORD(WINAPI *wf_close_fn)(HANDLE, void *);
typedef DWORD(WINAPI *wf_enum_fn)(HANDLE, void *, struct wf_if_list **);
typedef DWORD(WINAPI *wf_scan_fn)(HANDLE, const GUID *, void *, void *, void *);
typedef DWORD(WINAPI *wf_bss_fn)(HANDLE, const GUID *, void *, int, BOOL, void *,
                                 struct wf_bss_list **);
typedef void(WINAPI *wf_free_fn)(void *);

/*
 * Returns the channel number of a center frequency in MHz, or 0 if the
 * frequency is not in a known band. Sets *band to the band name.
 */
static unsigned wf_channel(unsigned mhz, const char **band)
{
    *band = "";
    if (mhz == 2484) {
        *band = "2.4 GHz";
        return 14;
    }
    if (mhz >= 2412 && mhz < 2484) {
        *band = "2.4 GHz";
        return (mhz - 2407) / 5;
    }
    if (mhz >= 5160 && mhz <= 5900) {
        *band = "5 GHz";
        return (mhz - 5000) / 5;
    }
    if (mhz >= 5955 && mhz <= 7115) {
        *band = "6 GHz";
        return (mhz - 5950) / 5;
    }
    return 0;
}

/*
 * Returns the name of a DOT11_PHY_TYPE value.
 */
static const char *wf_phy(int t)
{
    static const char *const names[] = {"Unknown", "FHSS", "DSSS", "IR", "802.11a",
                                        "802.11b", "802.11g", "802.11n", "802.11ac",
                                        "802.11ad", "802.11ax", "802.11be"};
    /* The values: unknown 0, fhss 1, dsss 2, irbaseband 3, ofdm 4, hrdsss 5,
     * erp 6, ht 7, vht 8, dmg 9, he 10, eht 11. */
    return t >= 0 && t < (int)(sizeof names / sizeof names[0]) ? names[t] : "Other";
}

/*
 * Writes a CSV field: in quotes, with each quote doubled.
 */
static void wf_csv(const char *text, BOOL last)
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
 * Writes the access points of one BSS list. adapter is the name of the
 * adapter. Returns the number of access points.
 */
static unsigned long wf_show(const struct wf_bss_list *l, const char *adapter, BOOL csv)
{
    DWORD i;

    for (i = 0; i < l->count; i++) {
        const struct wf_bss *b = &l->items[i];
        char ssid[33], mac[20], rssi[16], quality[16], chan[8] = "";
        const char *band;
        unsigned ch = wf_channel(b->center_khz / 1000, &band);
        ULONG n = b->ssid_length < 32 ? b->ssid_length : 32, k;
        for (k = 0; k < n; k++)
            ssid[k] = (b->ssid[k] >= 0x20 && b->ssid[k] < 0x7F) ? (char)b->ssid[k] : '?';
        ssid[n] = '\0';
        wsprintfA(mac, "%02X-%02X-%02X-%02X-%02X-%02X", b->bssid[0], b->bssid[1], b->bssid[2],
                  b->bssid[3], b->bssid[4], b->bssid[5]);
        wsprintfA(rssi, "%ld", (long)b->rssi);
        wsprintfA(quality, "%lu", (unsigned long)b->quality);
        if (ch != 0)
            wsprintfA(chan, "%u", ch);
        if (csv) {
            wf_csv(ssid, FALSE);
            wf_csv(mac, FALSE);
            wf_csv(rssi, FALSE);
            wf_csv(quality, FALSE);
            wf_csv(chan, FALSE);
            wf_csv(band, FALSE);
            wf_csv(wf_phy(b->phy_type), FALSE);
            wf_csv((b->capability & 0x10) != 0 ? "Yes" : "No", FALSE);
            wf_csv(adapter, TRUE);
        } else {
            printf("%-32s %s %5s dBm %3s%% %4s %-8s %-9s %s\n", ssid[0] != '\0' ? ssid : "(hidden)",
                   mac, rssi, quality, chan, band, wf_phy(b->phy_type),
                   (b->capability & 0x10) != 0 ? "Secured" : "Open");
        }
    }
    return l->count;
}

/*
 * Entry function of the "wifi" applet.
 */
int nb_applet_wifi(int argc, char **argv)
{
    wf_open_fn open_fn = (wf_open_fn)(void *)nb_proc("wlanapi.dll", "WlanOpenHandle");
    wf_close_fn close_fn = (wf_close_fn)(void *)nb_proc("wlanapi.dll", "WlanCloseHandle");
    wf_enum_fn enum_fn = (wf_enum_fn)(void *)nb_proc("wlanapi.dll", "WlanEnumInterfaces");
    wf_scan_fn scan_fn = (wf_scan_fn)(void *)nb_proc("wlanapi.dll", "WlanScan");
    wf_bss_fn bss_fn = (wf_bss_fn)(void *)nb_proc("wlanapi.dll", "WlanGetNetworkBssList");
    wf_free_fn free_fn = (wf_free_fn)(void *)nb_proc("wlanapi.dll", "WlanFreeMemory");
    struct wf_if_list *ifs = NULL;
    struct nb_getopt go;
    BOOL scan = FALSE, csv = FALSE;
    unsigned long total = 0;
    DWORD ver = 0, rc, i;
    HANDLE h = NULL;
    int c;

    memset(&go, 0, sizeof go);
    while ((c = nb_getopt(argc, argv, "sc", &go)) != -1) {
        if (c == 's') {
            scan = TRUE;
        } else if (c == 'c') {
            csv = TRUE;
        } else {
            go.index = -1;
            break;
        }
    }
    if (go.index != argc) {
        fprintf(stderr, "Usage: wifi [-s] [-c]\n"
                        "  -s  Start a new scan first and wait 4 seconds.\n"
                        "  -c  Write CSV.\n");
        return 2;
    }
    if (open_fn == NULL || close_fn == NULL || enum_fn == NULL || bss_fn == NULL ||
        free_fn == NULL) {
        fprintf(stderr, "wifi: this version of Windows has no Native Wi-Fi API\n");
        return 1;
    }
    /* Client version 2 is Vista; version 1 is XP SP3. */
    rc = open_fn(2, NULL, &ver, &h);
    if (rc != ERROR_SUCCESS)
        rc = open_fn(1, NULL, &ver, &h);
    if (rc != ERROR_SUCCESS) {
        nb_win_error("wifi", "cannot open the WLAN service", rc);
        return 1;
    }
    rc = enum_fn(h, NULL, &ifs);
    if (rc != ERROR_SUCCESS) {
        nb_win_error("wifi", "cannot list the Wi-Fi adapters", rc);
        close_fn(h, NULL);
        return 1;
    }
    if (scan && scan_fn != NULL) {
        for (i = 0; i < ifs->count; i++)
            scan_fn(h, &ifs->items[i].guid, NULL, NULL, NULL);
        Sleep(4000);
    }
    if (csv)
        printf("\"SSID\",\"BSSID\",\"RSSI\",\"Signal quality\",\"Channel\",\"Band\","
               "\"PHY type\",\"Secured\",\"Adapter\"\n");
    for (i = 0; i < ifs->count; i++) {
        struct wf_bss_list *l = NULL;
        char adapter[256];
        const struct wf_if *f = &ifs->items[i];
        nb_wide_to_ansi(f->description, lstrlenW(f->description), adapter, sizeof adapter);
        if (!csv)
            printf("Adapter: %s\n\n%-32s %-17s %9s %4s %4s %-8s %-9s %s\n", adapter, "SSID",
                   "BSSID", "RSSI", "Qual", "Chan", "Band", "PHY", "Security");
        /* 3 is dot11_BSS_type_any. */
        rc = bss_fn(h, &f->guid, NULL, 3, FALSE, NULL, &l);
        if (rc != ERROR_SUCCESS) {
            nb_win_error("wifi", adapter, rc);
            continue;
        }
        total += wf_show(l, adapter, csv);
        free_fn(l);
        if (!csv)
            printf("\n");
    }
    if (!csv)
        printf("%lu Wi-Fi adapters, %lu access points\n", (unsigned long)ifs->count, total);
    free_fn(ifs);
    close_fn(h, NULL);
    return 0;
}
