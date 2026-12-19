/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * dnscache.cpp - The "dnscache" applet. Shows the names in the DNS
 * cache of Windows and their records, or empties the cache.
 *
 * The functions are the same as those of DNSDataView's cache list
 * (DNS cache) and "ipconfig /displaydns".
 *
 * Usage: dnscache [-n] [-c] [text]
 *        dnscache -x
 *   -n    Show only the names and types. Do not read the records.
 *   -c    Write CSV.
 *   -x    Empty the DNS cache.
 *   text  Show only the names that contain this text.
 *
 * The applet uses DnsGetCacheDataTable and DnsQuery_A with
 * DNS_QUERY_NO_WIRE_QUERY, so that it does not send DNS requests. It
 * needs Windows 2000 or later and the DNS Client service.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>
#include <windns.h>

#include "../applet.h"
#include "../lib/nbutil.h"

/* Layout of an entry of DnsGetCacheDataTable. */
struct dc_entry {
    struct dc_entry *next;
    PWSTR name;
    WORD type;
    WORD data_length;
    DWORD flags;
};

typedef BOOL(WINAPI *dc_table_fn)(struct dc_entry **);
typedef DNS_STATUS(WINAPI *dc_query_fn)(PCSTR, WORD, DWORD, PVOID, PDNS_RECORDA *, PVOID *);
typedef void(WINAPI *dc_free_fn)(PVOID, DNS_FREE_TYPE);
typedef BOOL(WINAPI *dc_flush_fn)(void);

/*
 * Returns the name of a DNS record type, or writes the number into buf.
 */
static const char *dc_type(WORD type, char *buf)
{
    switch (type) {
    case DNS_TYPE_A: return "A";
    case DNS_TYPE_NS: return "NS";
    case DNS_TYPE_CNAME: return "CNAME";
    case DNS_TYPE_SOA: return "SOA";
    case DNS_TYPE_PTR: return "PTR";
    case DNS_TYPE_MX: return "MX";
    case DNS_TYPE_TEXT: return "TXT";
    case DNS_TYPE_AAAA: return "AAAA";
    case DNS_TYPE_SRV: return "SRV";
    case 65: return "HTTPS";
    default: sprintf(buf, "%u", (unsigned)type); return buf;
    }
}

/*
 * Writes the data of a record into buf (size bytes).
 */
static void dc_data(const DNS_RECORDA *r, char *buf, size_t size)
{
    const BYTE *b;

    buf[0] = '\0';
    switch (r->wType) {
    case DNS_TYPE_A:
        b = (const BYTE *)&r->Data.A.IpAddress;
        _snprintf(buf, size, "%u.%u.%u.%u", b[0], b[1], b[2], b[3]);
        break;
    case DNS_TYPE_AAAA: {
        const BYTE *a = (const BYTE *)&r->Data.AAAA.Ip6Address;
        size_t len = 0;
        int i;
        for (i = 0; i < 16 && len + 6 < size; i += 2)
            len += (size_t)sprintf(buf + len, "%s%x", i ? ":" : "", (a[i] << 8) | a[i + 1]);
        break;
    }
    case DNS_TYPE_CNAME:
    case DNS_TYPE_PTR:
    case DNS_TYPE_NS:
        _snprintf(buf, size, "%s", r->Data.PTR.pNameHost ? r->Data.PTR.pNameHost : "");
        break;
    case DNS_TYPE_MX:
        _snprintf(buf, size, "%u %s", (unsigned)r->Data.MX.wPreference,
                  r->Data.MX.pNameExchange ? r->Data.MX.pNameExchange : "");
        break;
    case DNS_TYPE_SRV:
        _snprintf(buf, size, "%u %u %u %s", (unsigned)r->Data.SRV.wPriority,
                  (unsigned)r->Data.SRV.wWeight, (unsigned)r->Data.SRV.wPort,
                  r->Data.SRV.pNameTarget ? r->Data.SRV.pNameTarget : "");
        break;
    default:
        _snprintf(buf, size, "(%u bytes)", (unsigned)r->wDataLength);
        break;
    }
    buf[size - 1] = '\0';
}

/*
 * Writes one row: the name, the type, the TTL and the data.
 */
static void dc_row(BOOL csv, const char *name, const char *type, const char *ttl,
                   const char *data)
{
    if (csv) {
        nb_csv_field(name, FALSE);
        nb_csv_field(type, FALSE);
        nb_csv_field(ttl, FALSE);
        nb_csv_field(data, TRUE);
    } else {
        printf("%-40s %-6s %8s  %s\n", name, type, ttl, data);
    }
}

/*
 * Entry function of the "dnscache" applet.
 */
int nb_applet_dnscache(int argc, char **argv)
{
    dc_table_fn table = (dc_table_fn)(void *)nb_proc("dnsapi.dll", "DnsGetCacheDataTable");
    dc_query_fn query = (dc_query_fn)(void *)nb_proc("dnsapi.dll", "DnsQuery_A");
    dc_free_fn dns_free = (dc_free_fn)(void *)nb_proc("dnsapi.dll", "DnsFree");
    struct dc_entry *list = NULL, *e;
    struct nb_getopt go;
    const char *filter = NULL;
    BOOL names = FALSE, csv = FALSE, flush = FALSE;
    unsigned long shown = 0;
    int c;

    memset(&go, 0, sizeof go);
    while ((c = nb_getopt(argc, argv, "ncx", &go)) != -1) {
        if (c == 'n')
            names = TRUE;
        else if (c == 'c')
            csv = TRUE;
        else if (c == 'x')
            flush = TRUE;
        else {
            fprintf(stderr, "Usage: dnscache [-n] [-c] [text]\n       dnscache -x\n");
            return 2;
        }
    }
    if (argc - go.index > 1) {
        fprintf(stderr, "Usage: dnscache [-n] [-c] [text]\n       dnscache -x\n");
        return 2;
    }
    if (go.index < argc)
        filter = argv[go.index];
    if (flush) {
        dc_flush_fn fl = (dc_flush_fn)(void *)nb_proc("dnsapi.dll", "DnsFlushResolverCache");
        if (fl == NULL || !fl()) {
            fprintf(stderr, "dnscache: cannot empty the DNS cache\n");
            return 1;
        }
        printf("The DNS cache is empty.\n");
        return 0;
    }
    if (table == NULL || query == NULL || dns_free == NULL) {
        fprintf(stderr, "dnscache: this Windows has no DNS cache list (Windows 2000 or later)\n");
        return 1;
    }
    if (!table(&list)) {
        fprintf(stderr, "dnscache: cannot read the DNS cache (is the DNS Client service on?)\n");
        return 1;
    }
    if (csv)
        printf("\"Name\",\"Type\",\"TTL\",\"Data\"\n");
    for (e = list; e != NULL; e = e->next) {
        char name[256], tbuf[16], ttl[16], data[300];
        PDNS_RECORDA recs = NULL, r;

        nb_wide_to_ansi(e->name, -1, name, sizeof name);
        if (filter != NULL && !nb_contains(name, filter))
            continue;
        shown++;
        if (names || query(name, e->type, DNS_QUERY_NO_WIRE_QUERY, NULL, &recs, NULL) != 0 ||
            recs == NULL) {
            dc_row(csv, name, dc_type(e->type, tbuf), "", "");
            continue;
        }
        for (r = recs; r != NULL; r = r->pNext) {
            sprintf(ttl, "%lu", (unsigned long)r->dwTtl);
            dc_data(r, data, sizeof data);
            dc_row(csv, r->pName ? r->pName : name, dc_type(r->wType, tbuf), ttl, data);
        }
        dns_free(recs, DnsFreeRecordList);
    }
    for (e = list; e != NULL;) {
        struct dc_entry *next = e->next;
        dns_free(e->name, DnsFreeFlat);
        dns_free(e, DnsFreeFlat);
        e = next;
    }
    if (!csv)
        fprintf(stderr, "dnscache: %lu names\n", shown);
    return 0;
}
