/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * routes.cpp - The "routes" applet. Shows the IPv4 routing table.
 *
 * The functions are the same as those of NetRouteView.
 *
 * Usage: routes [-c]
 *   -c  Write CSV.
 *
 * For each route, the applet shows the destination, the mask, the
 * gateway, the interface address, the metric, the type, the protocol
 * and the age. The data comes from GetIpForwardTable (iphlpapi.dll,
 * Windows 98 and NT 4.0 SP4 and later).
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbutil.h"

/* MIB_IPFORWARDROW. */
struct rt_row {
    DWORD dest, mask, policy, next_hop, if_index, type, proto, age, next_hop_as;
    DWORD metric1, metric2, metric3, metric4, metric5;
};

/* MIB_IPADDRROW. */
struct rt_addr {
    DWORD addr, index, mask, bcast, reasm;
    WORD reserved1, type;
};

typedef DWORD(WINAPI *rt_table_fn)(void *, ULONG *, BOOL);

/*
 * Writes an IPv4 address (in network byte order) as text into buf.
 * Returns buf.
 */
static char *rt_ip(DWORD a, char *buf)
{
    const BYTE *b = (const BYTE *)&a;
    wsprintfA(buf, "%u.%u.%u.%u", b[0], b[1], b[2], b[3]);
    return buf;
}

/*
 * Reads a table with the function fn into a new buffer. Returns NULL
 * if the function fails. The caller releases the buffer with
 * nb_free().
 */
static BYTE *rt_get(rt_table_fn fn)
{
    ULONG size = 0;
    BYTE *buf = NULL;
    int tries;

    for (tries = 0; tries < 4; tries++) {
        DWORD rc = fn(buf, &size, TRUE);
        if (rc == NO_ERROR && buf != NULL)
            return buf;
        if (rc != ERROR_INSUFFICIENT_BUFFER && rc != NO_ERROR)
            break;
        nb_free(buf);
        size += 1024;
        buf = (BYTE *)nb_alloc(size);
        if (buf == NULL)
            return NULL;
    }
    nb_free(buf);
    return NULL;
}

/*
 * Writes the address of the interface with the index idx into buf. The
 * address comes from the address table addrs. Writes the index if no
 * address agrees.
 */
static void rt_if_addr(const BYTE *addrs, DWORD idx, char *buf)
{
    if (addrs != NULL) {
        DWORD n = *(const DWORD *)addrs, i;
        const struct rt_addr *a = (const struct rt_addr *)(addrs + 4);
        for (i = 0; i < n; i++)
            if (a[i].index == idx) {
                rt_ip(a[i].addr, buf);
                return;
            }
    }
    wsprintfA(buf, "if %lu", (unsigned long)idx);
}

/*
 * Entry function of the "routes" applet.
 */
int nb_applet_routes(int argc, char **argv)
{
    static const char *const types[] = {"", "Other", "Invalid", "Direct", "Indirect"};
    static const char *const protos[] = {"",      "Other", "Local", "Static", "ICMP",
                                         "EGP",   "GGP",   "Hello", "RIP",    "IS-IS",
                                         "ES-IS", "Cisco", "BBN",   "OSPF",   "BGP"};
    rt_table_fn fwd = (rt_table_fn)(void *)nb_proc("iphlpapi.dll", "GetIpForwardTable");
    rt_table_fn addr = (rt_table_fn)(void *)nb_proc("iphlpapi.dll", "GetIpAddrTable");
    BYTE *table, *addrs = NULL;
    BOOL csv = FALSE;
    DWORD n, i;

    if (argc == 2 && (argv[1][0] == '-' || argv[1][0] == '/') && (argv[1][1] | 0x20) == 'c' &&
        argv[1][2] == '\0')
        csv = TRUE;
    else if (argc != 1) {
        fprintf(stderr, "Usage: routes [-c]\n  -c  Write CSV.\n");
        return 2;
    }
    if (fwd == NULL) {
        fprintf(stderr, "routes: this version of Windows has no iphlpapi.dll\n");
        return 1;
    }
    table = rt_get(fwd);
    if (table == NULL) {
        fprintf(stderr, "routes: cannot read the routing table\n");
        return 1;
    }
    if (addr != NULL)
        addrs = rt_get(addr);
    n = *(DWORD *)table;
    if (csv)
        printf("\"Destination\",\"Mask\",\"Gateway\",\"Interface\",\"Metric\",\"Type\","
               "\"Protocol\",\"Age (s)\"\n");
    else
        printf("%-16s %-16s %-16s %-16s %6s  %-9s %-10s %s\n", "Destination", "Mask", "Gateway",
               "Interface", "Metric", "Type", "Protocol", "Age (s)");
    for (i = 0; i < n; i++) {
        const struct rt_row *r = (const struct rt_row *)(table + 4) + i;
        char d[16], m[16], g[16], ifa[24], metric[16], age[16];
        const char *type = r->type < 5 ? types[r->type] : "?";
        const char *proto = r->proto < 15                ? protos[r->proto]
                            : r->proto == 10002 ? "Auto static"
                            : r->proto == 10006 ? "Static"
                            : r->proto == 10007 ? "Static (no DOD)"
                                                : "?";
        rt_ip(r->dest, d);
        rt_ip(r->mask, m);
        rt_ip(r->next_hop, g);
        rt_if_addr(addrs, r->if_index, ifa);
        wsprintfA(metric, "%lu", (unsigned long)r->metric1);
        wsprintfA(age, "%lu", (unsigned long)r->age);
        if (csv)
            printf("\"%s\",\"%s\",\"%s\",\"%s\",\"%s\",\"%s\",\"%s\",\"%s\"\n", d, m, g, ifa,
                   metric, type, proto, age);
        else
            printf("%-16s %-16s %-16s %-16s %6s  %-9s %-10s %s\n", d, m, g, ifa, metric, type,
                   proto, age);
    }
    if (!csv)
        printf("\n%lu routes\n", (unsigned long)n);
    nb_free(addrs);
    nb_free(table);
    return 0;
}
