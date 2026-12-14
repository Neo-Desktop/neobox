/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * dnsquery.cpp - The "dnsquery" applet. Asks DNS servers for the
 * records of a name.
 *
 * The functions are the same as those of DNSDataView.
 *
 * Usage: dnsquery [-t type] [-s server] [-w] name
 *   -t  The record type: A, AAAA, CNAME, MX, NS, PTR, SOA, SRV, TXT or
 *       ANY. The default is A. For an IPv4 address and type PTR, the
 *       applet makes the in-addr.arpa name.
 *   -s  Ask this DNS server (an IPv4 address), not the servers of
 *       Windows.
 *   -w  Do not use the DNS cache or the hosts file.
 *
 * The applet uses DnsQuery_A (dnsapi.dll, Windows 2000 and later). On
 * older versions, it shows the A records from gethostbyname only.
 */
#include <winsock.h>
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbutil.h"

#define DQ_FREE_RECORD_LIST 1
#define DQ_BYPASS_CACHE 0x00000008
#define DQ_NO_HOSTS_FILE 0x00000040
#define DQ_WIRE_ONLY 0x00000100

/* The record types that the applet knows. */
static const struct {
    const char *name;
    WORD type;
} dq_types[] = {
    {"A", 1},    {"NS", 2},    {"CNAME", 5}, {"SOA", 6},     {"PTR", 12},
    {"MX", 15},  {"TXT", 16},  {"AAAA", 28}, {"SRV", 33},    {"ANY", 255},
};

/* DNS_RECORDA, with the data types that the applet shows. */
struct dq_record {
    struct dq_record *next;
    char *name;
    WORD type;
    WORD data_length;
    DWORD flags;
    DWORD ttl;
    DWORD reserved;
    union {
        DWORD a;
        BYTE aaaa[16];
        char *host; /* CNAME, NS, PTR. */
        struct {
            char *exchange;
            WORD preference;
        } mx;
        struct {
            DWORD count;
            char *strings[1];
        } txt;
        struct {
            char *primary;
            char *admin;
            DWORD serial, refresh, retry, expire, ttl;
        } soa;
        struct {
            char *target;
            WORD priority, weight, port;
        } srv;
    } data;
};

/* IP4_ARRAY with one address. */
struct dq_servers {
    DWORD count;
    DWORD addr[1];
};

typedef LONG(WINAPI *dq_query_fn)(const char *, WORD, DWORD, void *, struct dq_record **, void *);
typedef void(WINAPI *dq_free_fn)(struct dq_record *, int);

/*
 * Returns the name of a record type, or NULL if the type is not known.
 */
static const char *dq_type_name(WORD type)
{
    size_t i;

    for (i = 0; i < sizeof dq_types / sizeof dq_types[0]; i++)
        if (dq_types[i].type == type)
            return dq_types[i].name;
    return NULL;
}

/*
 * Parses an IPv4 address "a.b.c.d" into four bytes. Returns TRUE if the
 * text is a correct address.
 */
static BOOL dq_ipv4(const char *text, BYTE *out)
{
    int i;

    for (i = 0; i < 4; i++) {
        unsigned v = 0, digits = 0;
        while (*text >= '0' && *text <= '9' && digits < 4) {
            v = v * 10 + (unsigned)(*text++ - '0');
            digits++;
        }
        if (digits == 0 || v > 255 || (i < 3 && *text++ != '.'))
            return FALSE;
        out[i] = (BYTE)v;
    }
    return *text == '\0';
}

/*
 * Writes the data of one record as text into out (size bytes).
 */
static void dq_data(const struct dq_record *r, char *out, size_t size)
{
    const BYTE *b;
    DWORD i;

    out[0] = '\0';
    switch (r->type) {
    case 1:
        b = (const BYTE *)&r->data.a;
        snprintf(out, size, "%u.%u.%u.%u", b[0], b[1], b[2], b[3]);
        break;
    case 28:
        b = r->data.aaaa;
        snprintf(out, size, "%x:%x:%x:%x:%x:%x:%x:%x", (b[0] << 8) | b[1], (b[2] << 8) | b[3],
                 (b[4] << 8) | b[5], (b[6] << 8) | b[7], (b[8] << 8) | b[9],
                 (b[10] << 8) | b[11], (b[12] << 8) | b[13], (b[14] << 8) | b[15]);
        break;
    case 2:
    case 5:
    case 12: snprintf(out, size, "%s", r->data.host != NULL ? r->data.host : ""); break;
    case 15:
        snprintf(out, size, "%u %s", r->data.mx.preference,
                 r->data.mx.exchange != NULL ? r->data.mx.exchange : "");
        break;
    case 16:
        for (i = 0; i < r->data.txt.count; i++) {
            size_t n = strlen(out);
            if (n + 4 >= size)
                break;
            snprintf(out + n, size - n, "%s\"%s\"", i > 0 ? " " : "",
                     r->data.txt.strings[i] != NULL ? r->data.txt.strings[i] : "");
        }
        break;
    case 6:
        snprintf(out, size, "%s %s %lu %lu %lu %lu %lu",
                 r->data.soa.primary != NULL ? r->data.soa.primary : "",
                 r->data.soa.admin != NULL ? r->data.soa.admin : "",
                 (unsigned long)r->data.soa.serial, (unsigned long)r->data.soa.refresh,
                 (unsigned long)r->data.soa.retry, (unsigned long)r->data.soa.expire,
                 (unsigned long)r->data.soa.ttl);
        break;
    case 33:
        snprintf(out, size, "%u %u %u %s", r->data.srv.priority, r->data.srv.weight,
                 r->data.srv.port, r->data.srv.target != NULL ? r->data.srv.target : "");
        break;
    default: snprintf(out, size, "(%u bytes of data)", r->data_length); break;
    }
    out[size - 1] = '\0';
}

/*
 * Shows the A records of name with gethostbyname. The applet uses it
 * when Windows has no DnsQuery_A. Returns the exit code.
 */
static int dq_fallback(const char *name)
{
    WSADATA wd;
    struct hostent *he;
    int i;

    if (WSAStartup(MAKEWORD(1, 1), &wd) != 0) {
        fprintf(stderr, "dnsquery: Windows Sockets is not available\n");
        return 1;
    }
    he = gethostbyname(name);
    if (he == NULL) {
        fprintf(stderr, "dnsquery: %s was not found (error %d)\n", name, WSAGetLastError());
        WSACleanup();
        return 1;
    }
    printf("%-40s %-6s %8s  %s\n", "Name", "Type", "TTL", "Data");
    for (i = 0; he->h_addr_list[i] != NULL; i++) {
        const BYTE *b = (const BYTE *)he->h_addr_list[i];
        printf("%-40s %-6s %8s  %u.%u.%u.%u\n", he->h_name, "A", "", b[0], b[1], b[2], b[3]);
    }
    WSACleanup();
    return 0;
}

/*
 * Writes the usage text.
 */
static void dq_usage(void)
{
    fprintf(stderr, "Usage: dnsquery [-t type] [-s server] [-w] name\n"
                    "  -t  The record type: A, AAAA, CNAME, MX, NS, PTR, SOA, SRV, TXT or ANY.\n"
                    "  -s  Ask this DNS server (an IPv4 address).\n"
                    "  -w  Do not use the DNS cache or the hosts file.\n");
}

/*
 * Entry function of the "dnsquery" applet.
 */
int nb_applet_dnsquery(int argc, char **argv)
{
    dq_query_fn query = (dq_query_fn)(void *)nb_proc("dnsapi.dll", "DnsQuery_A");
    dq_free_fn free_list = (dq_free_fn)(void *)nb_proc("dnsapi.dll", "DnsRecordListFree");
    struct dq_servers servers;
    struct dq_record *list = NULL, *r;
    struct nb_getopt go;
    const char *server = NULL;
    char name[300];
    WORD type = 1;
    DWORD options = 0;
    BOOL bad = FALSE;
    BYTE ip[4];
    LONG rc;
    size_t i;
    int c;

    memset(&go, 0, sizeof go);
    while ((c = nb_getopt(argc, argv, "t:s:w", &go)) != -1) {
        switch (c) {
        case 't':
            type = 0;
            for (i = 0; i < sizeof dq_types / sizeof dq_types[0]; i++)
                if (lstrcmpiA(go.arg, dq_types[i].name) == 0)
                    type = dq_types[i].type;
            if (type == 0) {
                fprintf(stderr, "dnsquery: unknown record type %s\n", go.arg);
                return 2;
            }
            break;
        case 's': server = go.arg; break;
        case 'w': options |= DQ_BYPASS_CACHE | DQ_NO_HOSTS_FILE | DQ_WIRE_ONLY; break;
        default: bad = TRUE; break;
        }
    }
    if (bad || go.index != argc - 1) {
        dq_usage();
        return 2;
    }
    lstrcpynA(name, argv[go.index], sizeof name);
    if (type == 12 && dq_ipv4(name, ip))
        snprintf(name, sizeof name, "%u.%u.%u.%u.in-addr.arpa", ip[3], ip[2], ip[1], ip[0]);
    memset(&servers, 0, sizeof servers);
    if (server != NULL) {
        if (!dq_ipv4(server, ip)) {
            fprintf(stderr, "dnsquery: %s is not an IPv4 address\n", server);
            return 2;
        }
        servers.count = 1;
        memcpy(&servers.addr[0], ip, 4);
        options |= DQ_BYPASS_CACHE;
    }
    if (query == NULL || free_list == NULL) {
        if (type != 1 || server != NULL) {
            fprintf(stderr, "dnsquery: this version of Windows can show A records only\n");
            return 1;
        }
        return dq_fallback(name);
    }
    rc = query(name, type, options, server != NULL ? &servers : NULL, &list, NULL);
    if (rc != 0) {
        nb_win_error("dnsquery", name, (DWORD)rc);
        return 1;
    }
    printf("%-40s %-6s %8s  %s\n", "Name", "Type", "TTL", "Data");
    for (r = list; r != NULL; r = r->next) {
        char data[1024], tname[16];
        const char *t = dq_type_name(r->type);
        if (t == NULL) {
            wsprintfA(tname, "%u", r->type);
            t = tname;
        }
        dq_data(r, data, sizeof data);
        printf("%-40s %-6s %8lu  %s\n", r->name != NULL ? r->name : "", t,
               (unsigned long)r->ttl, data);
    }
    free_list(list, DQ_FREE_RECORD_LIST);
    return 0;
}
