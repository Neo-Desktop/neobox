/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * netif.cpp - The "netif" applet. Shows the network adapters, their
 * addresses and their counters.
 *
 * The functions are the same as those of NetworkInterfacesView (list
 * only).
 *
 * Usage: netif [-c]
 *   -c  Write CSV.
 *
 * The applet uses GetAdaptersInfo and GetIfEntry of IPHLPAPI.DLL
 * (Windows 98, NT 4.0 SP4 and later). Windows 95 has no IPHLPAPI.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbutil.h"

/* MIB_IFROW. */
struct ni_ifrow {
    WCHAR name[256];
    DWORD index, type, mtu, speed, phys_len;
    BYTE phys[8];
    DWORD admin_status, oper_status, last_change;
    DWORD in_octets, in_ucast, in_nucast, in_discards, in_errors, in_unknown;
    DWORD out_octets, out_ucast, out_nucast, out_discards, out_errors, out_qlen;
    DWORD descr_len;
    BYTE descr[256];
};

/* IP_ADDR_STRING. */
struct ni_ip_string {
    struct ni_ip_string *next;
    char address[16], mask[16];
    DWORD context;
};

/* IP_ADAPTER_INFO. */
struct ni_adapter {
    struct ni_adapter *next;
    DWORD combo_index;
    char name[260];
    char description[132];
    UINT address_length;
    BYTE address[8];
    DWORD index;
    UINT type;
    UINT dhcp_enabled;
    struct ni_ip_string *current;
    struct ni_ip_string ip_list, gateway_list, dhcp_server;
    BOOL have_wins;
    struct ni_ip_string primary_wins, secondary_wins;
    LONG_PTR lease_obtained, lease_expires;
};

typedef DWORD(WINAPI *ni_adapters_fn)(struct ni_adapter *, ULONG *);
typedef DWORD(WINAPI *ni_if_fn)(struct ni_ifrow *);

/*
 * Writes a CSV field: in quotes, with each quote doubled.
 */
static void ni_csv(const char *text, BOOL last)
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
 * Writes a list of IP addresses ("a/mask, b/mask") into buf. with_mask
 * adds the subnet mask.
 */
static void ni_ips(const struct ni_ip_string *s, BOOL with_mask, char *buf, size_t size)
{
    buf[0] = '\0';
    for (; s != NULL; s = s->next) {
        char one[40];
        if (s->address[0] == '\0' || strcmp(s->address, "0.0.0.0") == 0)
            continue;
        if (with_mask)
            sprintf(one, "%.15s/%.15s", s->address, s->mask);
        else
            sprintf(one, "%.15s", s->address);
        if (strlen(buf) + strlen(one) + 3 > size)
            break;
        if (buf[0] != '\0')
            strcat(buf, ", ");
        strcat(buf, one);
    }
}

/*
 * Returns the name of an interface type.
 */
static const char *ni_type(UINT type)
{
    switch (type) {
    case 6: return "Ethernet";
    case 71: return "Wi-Fi";
    case 23: return "PPP";
    case 24: return "Loopback";
    case 131: return "Tunnel";
    default: return "Other";
    }
}

/*
 * Returns the state of an interface: Vista and later give
 * IF_OPER_STATUS values, older versions MIB_IF_OPER_STATUS values.
 */
static const char *ni_state(DWORD oper)
{
    if (oper == 1 || oper == 4 || oper == 5)
        return "Connected";
    if (oper == 0 || oper == 2 || oper == 7)
        return "Disconnected";
    return "Other";
}

/*
 * Entry function of the "netif" applet.
 */
int nb_applet_netif(int argc, char **argv)
{
    ni_adapters_fn adapters = (ni_adapters_fn)(void *)nb_proc("iphlpapi.dll", "GetAdaptersInfo");
    ni_if_fn get_if = (ni_if_fn)(void *)nb_proc("iphlpapi.dll", "GetIfEntry");
    struct nb_getopt st;
    struct ni_adapter *list, *a;
    ULONG size = 0;
    BOOL csv = FALSE;
    unsigned long count = 0;
    int c;

    memset(&st, 0, sizeof st);
    while ((c = nb_getopt(argc, argv, "c", &st)) != -1) {
        if (c == 'c') {
            csv = TRUE;
        } else {
            fprintf(stderr, "Usage: netif [-c]\n  -c  Write CSV.\n");
            return 2;
        }
    }
    if (st.index < argc) {
        fprintf(stderr, "Usage: netif [-c]\n  -c  Write CSV.\n");
        return 2;
    }
    if (adapters == NULL) {
        fprintf(stderr, "netif: this Windows has no IP Helper (Windows 98, NT 4.0 SP4 or later)\n");
        return 1;
    }
    if (adapters(NULL, &size) != ERROR_BUFFER_OVERFLOW || size == 0) {
        if (!csv)
            printf("0 network adapters.\n");
        return 0;
    }
    list = (struct ni_adapter *)nb_alloc(size);
    if (list == NULL)
        return 1;
    if (adapters(list, &size) != ERROR_SUCCESS) {
        nb_win_error("netif", "cannot read the network adapters", GetLastError());
        nb_free(list);
        return 1;
    }
    if (csv)
        printf("Name,Description,Type,State,MAC Address,IP Addresses,Gateway,DHCP,"
               "Speed,Bytes Received,Bytes Sent\n");
    for (a = list; a != NULL; a = a->next) {
        struct ni_ifrow row;
        char mac[32], ips[512], gw[256], speed[32], rx[32], tx[32];
        const char *state = "-";
        UINT i;

        memset(&row, 0, sizeof row);
        row.index = a->index;
        speed[0] = rx[0] = tx[0] = '\0';
        if (get_if != NULL && get_if(&row) == NO_ERROR) {
            state = ni_state(row.oper_status);
            sprintf(speed, "%lu Mbps", (unsigned long)(row.speed / 1000000UL));
            nb_format_u64(row.in_octets, rx, TRUE);
            nb_format_u64(row.out_octets, tx, TRUE);
        }
        mac[0] = '\0';
        for (i = 0; i < a->address_length && i < 8; i++)
            sprintf(mac + strlen(mac), "%s%02X", i ? "-" : "", a->address[i]);
        ni_ips(&a->ip_list, TRUE, ips, sizeof ips);
        ni_ips(&a->gateway_list, FALSE, gw, sizeof gw);
        count++;
        if (csv) {
            ni_csv(a->name, FALSE);
            ni_csv(a->description, FALSE);
            ni_csv(ni_type(a->type), FALSE);
            ni_csv(state, FALSE);
            ni_csv(mac, FALSE);
            ni_csv(ips, FALSE);
            ni_csv(gw, FALSE);
            ni_csv(a->dhcp_enabled ? "Yes" : "No", FALSE);
            ni_csv(speed, FALSE);
            ni_csv(rx, FALSE);
            ni_csv(tx, TRUE);
            continue;
        }
        printf("%s\n", a->description);
        printf("  Name:      %s\n", a->name);
        printf("  Type:      %s   State: %s   Speed: %s\n", ni_type(a->type), state,
               speed[0] ? speed : "-");
        printf("  MAC:       %s\n", mac[0] ? mac : "-");
        printf("  IP:        %s\n", ips[0] ? ips : "-");
        printf("  Gateway:   %s\n", gw[0] ? gw : "-");
        printf("  DHCP:      %s\n", a->dhcp_enabled ? "Yes" : "No");
        if (rx[0])
            printf("  Received:  %s bytes   Sent: %s bytes\n", rx, tx);
        printf("\n");
    }
    nb_free(list);
    if (!csv)
        printf("%lu network adapters.\n", count);
    return 0;
}
