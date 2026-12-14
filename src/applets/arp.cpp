/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * arp.cpp - The "arp" applet. Shows the ARP table (the IPv4 addresses
 * and the MAC addresses of the computers on the local network), or
 * scans a range of addresses to find the computers that answer.
 *
 * The functions are the same as those of the scan part of
 * WakeMeOnLan and of Wireless Network Watcher (without the sniffer).
 *
 * Usage: arp [-c]
 *        arp -s range [-r] [-c]
 *   (none)  Show the ARP table.
 *   -s      Send an ARP request to each address in the range. The
 *           range is "a.b.c.d/nn", "a.b.c.d-e" or "a.b.c.d-a.b.c.e".
 *           The applet scans 4096 addresses at most.
 *   -r      With -s: also find the host name of each address.
 *   -c      Write CSV.
 *
 * The table needs Windows 98 or NT 4.0 SP4 and later. The scan needs
 * SendARP (Windows 2000 and later). It finds only computers on the
 * same subnet, because ARP does not go through routers.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>
#include <winsock.h>

#include "../applet.h"
#include "../lib/nbutil.h"

#define ARP_MAX_SCAN 4096
#define ARP_THREADS 64

/* MIB_IPNETROW. */
struct arp_row {
    DWORD index, phys_len;
    BYTE phys[8];
    DWORD addr, type;
};

typedef DWORD(WINAPI *arp_table_fn)(void *, ULONG *, BOOL);
typedef DWORD(WINAPI *arp_send_fn)(ULONG, ULONG, void *, ULONG *);

/* One address of a scan and its result. */
struct arp_target {
    DWORD addr;  /* Network byte order. */
    BYTE mac[8]; /* The MAC address, if found. */
    ULONG mac_len;
    BOOL found;
};

/* The shared state of the scan threads. */
static struct {
    arp_send_fn send;
    struct arp_target *targets;
    LONG count;
    volatile LONG next;
} arp_scan;

/*
 * Writes an IPv4 address (in network byte order) as text into buf.
 * Returns buf.
 */
static char *arp_ip(DWORD a, char *buf)
{
    const BYTE *b = (const BYTE *)&a;
    sprintf(buf, "%u.%u.%u.%u", b[0], b[1], b[2], b[3]);
    return buf;
}

/*
 * Writes a MAC address of len bytes as "AA-BB-CC-DD-EE-FF" into buf.
 */
static void arp_mac(const BYTE *mac, DWORD len, char *buf)
{
    DWORD i;

    buf[0] = '\0';
    for (i = 0; i < len && i < 8; i++)
        sprintf(buf + i * 3, i + 1 < len ? "%02X-" : "%02X", mac[i]);
}

/*
 * Writes one result row: the address, the MAC address, the type and
 * the host name.
 */
static void arp_print(const char *ip, const char *mac, const char *type, const char *host,
                      BOOL csv)
{
    if (csv) {
        nb_csv_field(ip, FALSE);
        nb_csv_field(mac, FALSE);
        nb_csv_field(type, FALSE);
        nb_csv_field(host, TRUE);
    } else {
        printf("%-16s %-18s %-8s %s\n", ip, mac, type, host);
    }
}

/*
 * Compares two ARP rows by the interface and the address, for qsort.
 */
static int arp_cmp_rows(const void *a, const void *b)
{
    const struct arp_row *x = (const struct arp_row *)a, *y = (const struct arp_row *)b;
    DWORD xa = ntohl(x->addr), ya = ntohl(y->addr);

    if (x->index != y->index)
        return x->index < y->index ? -1 : 1;
    return xa < ya ? -1 : (xa > ya ? 1 : 0);
}

/*
 * Shows the ARP table. Returns the exit code.
 */
static int arp_table(BOOL csv)
{
    static const char *const types[] = {"", "other", "invalid", "dynamic", "static"};
    arp_table_fn fn = (arp_table_fn)(void *)nb_proc("iphlpapi.dll", "GetIpNetTable");
    ULONG size = 0;
    BYTE *buf = NULL;
    DWORD rc = ERROR_INSUFFICIENT_BUFFER, n, i;
    struct arp_row *rows;
    int tries;

    if (fn == NULL) {
        fprintf(stderr, "arp: this Windows has no GetIpNetTable (iphlpapi.dll)\n");
        return 1;
    }
    for (tries = 0; tries < 4 && rc == ERROR_INSUFFICIENT_BUFFER; tries++) {
        nb_free(buf);
        size += 1024;
        buf = (BYTE *)nb_alloc(size);
        if (buf == NULL) {
            fprintf(stderr, "arp: not sufficient memory\n");
            return 1;
        }
        rc = fn(buf, &size, FALSE);
    }
    if (rc == ERROR_NO_DATA) {
        rc = NO_ERROR;
        *(DWORD *)buf = 0;
    }
    if (rc != NO_ERROR) {
        nb_win_error("arp", "cannot read the ARP table", rc);
        nb_free(buf);
        return 1;
    }
    n = *(DWORD *)buf;
    rows = (struct arp_row *)(buf + 4);
    qsort(rows, n, sizeof *rows, arp_cmp_rows);
    if (csv)
        printf("\"Address\",\"MAC Address\",\"Type\",\"Host\"\n");
    else
        printf("%-16s %-18s %-8s %s\n", "Address", "MAC Address", "Type", "Interface");
    for (i = 0; i < n; i++) {
        char ip[20], mac[32], idx[16];

        arp_ip(rows[i].addr, ip);
        arp_mac(rows[i].phys, rows[i].phys_len, mac);
        sprintf(idx, csv ? "" : "if %lu", (unsigned long)rows[i].index);
        arp_print(ip, mac, rows[i].type <= 4 ? types[rows[i].type] : "?", idx, csv);
    }
    nb_free(buf);
    return 0;
}

/*
 * Converts the text of an IPv4 address into a host-order number.
 * Returns FALSE if the text is not an address.
 */
static BOOL arp_parse_ip(const char *text, DWORD *out)
{
    unsigned long a, b, c, d;
    char extra;

    if (sscanf(text, "%lu.%lu.%lu.%lu%c", &a, &b, &c, &d, &extra) != 4 || a > 255 ||
        b > 255 || c > 255 || d > 255)
        return FALSE;
    *out = (DWORD)((a << 24) | (b << 16) | (c << 8) | d);
    return TRUE;
}

/*
 * Converts a range text into the first and the last address (host
 * order). For a /nn range, the function leaves out the network and the
 * broadcast addresses. Returns FALSE if the text is not a range.
 */
static BOOL arp_parse_range(const char *text, DWORD *first, DWORD *last)
{
    char buf[64];
    char *sep;
    unsigned long n;
    DWORD a, b;

    lstrcpynA(buf, text, sizeof buf);
    if ((sep = strchr(buf, '/')) != NULL) {
        *sep++ = '\0';
        if (!arp_parse_ip(buf, &a) || !nb_parse_ulong(sep, &n) || n < 16 || n > 32)
            return FALSE;
        if (n >= 31) {
            *first = a;
            *last = n == 32 ? a : (a | 1);
            return TRUE;
        }
        a &= 0xFFFFFFFFUL << (32 - n);
        *first = a + 1;
        *last = (a | (0xFFFFFFFFUL >> n)) - 1;
        return TRUE;
    }
    if ((sep = strchr(buf, '-')) != NULL) {
        *sep++ = '\0';
        if (!arp_parse_ip(buf, &a))
            return FALSE;
        if (strchr(sep, '.') != NULL) {
            if (!arp_parse_ip(sep, &b))
                return FALSE;
        } else {
            if (!nb_parse_ulong(sep, &n) || n > 255)
                return FALSE;
            b = (a & 0xFFFFFF00UL) | n;
        }
        if (b < a)
            return FALSE;
        *first = a;
        *last = b;
        return TRUE;
    }
    if (!arp_parse_ip(buf, &a))
        return FALSE;
    *first = *last = a;
    return TRUE;
}

/*
 * Thread function of the scan. Takes the next address from the shared
 * list until no address stays.
 */
static DWORD WINAPI arp_worker(LPVOID unused)
{
    (void)unused;
    for (;;) {
        LONG i = InterlockedIncrement(&arp_scan.next) - 1;
        struct arp_target *t;

        if (i >= arp_scan.count)
            break;
        t = &arp_scan.targets[i];
        t->mac_len = sizeof t->mac;
        t->found = arp_scan.send(t->addr, 0, t->mac, &t->mac_len) == NO_ERROR &&
                   t->mac_len > 0;
    }
    return 0;
}

/*
 * Scans the addresses from first to last (host order). Returns the
 * exit code: 1 if no computer answered.
 */
static int arp_scan_range(DWORD first, DWORD last, BOOL resolve, BOOL csv)
{
    HANDLE threads[ARP_THREADS];
    int nthreads = 0, found = 0, i;
    WSADATA wsa;
    BOOL sock = FALSE;

    arp_scan.send = (arp_send_fn)(void *)nb_proc("iphlpapi.dll", "SendARP");
    if (arp_scan.send == NULL) {
        fprintf(stderr, "arp: this Windows has no SendARP (Windows 2000 and later)\n");
        return 1;
    }
    arp_scan.count = (LONG)(last - first + 1);
    arp_scan.next = 0;
    arp_scan.targets = (struct arp_target *)nb_alloc((size_t)arp_scan.count *
                                                     sizeof(struct arp_target));
    if (arp_scan.targets == NULL) {
        fprintf(stderr, "arp: not sufficient memory\n");
        return 1;
    }
    for (i = 0; i < arp_scan.count; i++)
        arp_scan.targets[i].addr = htonl(first + (DWORD)i);
    if (!csv)
        fprintf(stderr, "Scanning %ld addresses...\n", (long)arp_scan.count);
    for (i = 0; i < ARP_THREADS && i < arp_scan.count; i++) {
        DWORD tid;
        threads[nthreads] = CreateThread(NULL, 0, arp_worker, NULL, 0, &tid);
        if (threads[nthreads] != NULL)
            nthreads++;
    }
    if (nthreads == 0)
        arp_worker(NULL);
    for (i = 0; i < nthreads; i++) {
        WaitForSingleObject(threads[i], INFINITE);
        CloseHandle(threads[i]);
    }

    if (resolve)
        sock = WSAStartup(MAKEWORD(1, 1), &wsa) == 0;
    if (csv)
        printf("\"Address\",\"MAC Address\",\"Type\",\"Host\"\n");
    else
        printf("%-16s %-18s %-8s %s\n", "Address", "MAC Address", "Type", "Host");
    for (i = 0; i < arp_scan.count; i++) {
        const struct arp_target *t = &arp_scan.targets[i];
        char ip[20], mac[32], host[256];

        if (!t->found)
            continue;
        arp_ip(t->addr, ip);
        arp_mac(t->mac, t->mac_len, mac);
        host[0] = '\0';
        if (sock) {
            struct hostent *he = gethostbyaddr((const char *)&t->addr, 4, AF_INET);
            if (he != NULL && he->h_name != NULL)
                lstrcpynA(host, he->h_name, sizeof host);
        }
        arp_print(ip, mac, "answer", host, csv);
        found++;
    }
    if (sock)
        WSACleanup();
    nb_free(arp_scan.targets);
    if (!csv)
        printf("%d of %ld addresses answered.\n", found, (long)arp_scan.count);
    return found > 0 ? 0 : 1;
}

/*
 * Entry function of the "arp" applet.
 */
int nb_applet_arp(int argc, char **argv)
{
    struct nb_getopt go;
    const char *range = NULL;
    BOOL csv = FALSE, resolve = FALSE, bad = FALSE;
    DWORD first = 0, last = 0;
    int c;

    memset(&go, 0, sizeof go);
    while ((c = nb_getopt(argc, argv, "s:rc", &go)) != -1) {
        if (c == 's')
            range = go.arg;
        else if (c == 'r')
            resolve = TRUE;
        else if (c == 'c')
            csv = TRUE;
        else
            bad = TRUE;
    }
    if (range != NULL &&
        (!arp_parse_range(range, &first, &last) || last - first >= ARP_MAX_SCAN)) {
        fprintf(stderr, "arp: %s is not a range of %d addresses or less\n", range,
                ARP_MAX_SCAN);
        return 2;
    }
    if (bad || go.index < argc || (resolve && range == NULL)) {
        fprintf(stderr, "Usage: arp [-c]\n"
                        "       arp -s range [-r] [-c]\n"
                        "  -s  Scan a range: a.b.c.d/nn, a.b.c.d-e or a.b.c.d-a.b.c.e.\n"
                        "  -r  Also find the host names.\n"
                        "  -c  Write CSV.\n");
        return 2;
    }
    if (range != NULL)
        return arp_scan_range(first, last, resolve, csv);
    return arp_table(csv);
}
