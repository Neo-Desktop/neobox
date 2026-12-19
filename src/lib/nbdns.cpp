/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * nbdns.cpp - DNS messages (RFC 1035, 3596, 4034, 6891 and 8659):
 * makes queries, reads answers, shows records in the text format of
 * zone files, and sends queries with UDP or TCP.
 */
#include <winsock.h>

#include "nbdns.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "nbutil.h"

/* The names of the record types that the functions know. */
static const struct {
    const char *name;
    WORD type;
} dns_types[] = {
    {"A", 1},       {"NS", 2},      {"CNAME", 5},  {"SOA", 6},     {"PTR", 12},
    {"HINFO", 13},  {"MX", 15},     {"TXT", 16},   {"AAAA", 28},   {"SRV", 33},
    {"NAPTR", 35},  {"DNAME", 39},  {"OPT", 41},   {"DS", 43},     {"SSHFP", 44},
    {"RRSIG", 46},  {"NSEC", 47},   {"DNSKEY", 48}, {"NSEC3", 50}, {"TLSA", 52},
    {"SVCB", 64},   {"HTTPS", 65},  {"SPF", 99},   {"AXFR", 252},  {"ANY", 255},
    {"CAA", 257},
};

/* The names of the classes. */
static const struct {
    const char *name;
    WORD qclass;
} dns_classes[] = {{"IN", 1}, {"CH", 3}, {"HS", 4}, {"ANY", 255}};

/* The names of the response codes 0 to 10. */
static const char *const dns_rcodes[] = {"NOERROR", "FORMERR", "SERVFAIL", "NXDOMAIN",
                                         "NOTIMP",  "REFUSED", "YXDOMAIN", "YXRRSET",
                                         "NXRRSET", "NOTAUTH", "NOTZONE"};

/* A text buffer that the record functions add to. */
struct dns_out {
    char *p;     /* The buffer. */
    DWORD size;  /* The size of the buffer. */
    DWORD n;     /* The length of the text. */
};

/*
 * Reads a 16-bit value in network byte order.
 */
static WORD dns_get16(const BYTE *p)
{
    return (WORD)((p[0] << 8) | p[1]);
}

/*
 * Reads a 32-bit value in network byte order.
 */
static DWORD dns_get32(const BYTE *p)
{
    return ((DWORD)p[0] << 24) | ((DWORD)p[1] << 16) | ((DWORD)p[2] << 8) | p[3];
}

/*
 * Writes a 16-bit value in network byte order.
 */
static void dns_put16(BYTE *p, WORD v)
{
    p[0] = (BYTE)(v >> 8);
    p[1] = (BYTE)v;
}

/*
 * Adds formatted text to o. The text stops at the end of the buffer.
 */
static void dns_printf(struct dns_out *o, const char *fmt, ...)
{
    va_list ap;
    int r;

    if (o->n + 1 >= o->size)
        return;
    va_start(ap, fmt);
    r = _vsnprintf(o->p + o->n, o->size - o->n - 1, fmt, ap);
    va_end(ap);
    if (r < 0 || (DWORD)r >= o->size - o->n - 1)
        o->n = o->size - 1;
    else
        o->n += (DWORD)r;
    o->p[o->n] = '\0';
}

/*
 * Adds one byte of a name or a character string to o, with the escapes
 * of the zone file format. quoted is TRUE in a quoted string.
 */
static void dns_put_char(struct dns_out *o, BYTE c, BOOL quoted)
{
    if (c < 0x20 || c > 0x7E)
        dns_printf(o, "\\%03u", c);
    else if (c == '"' || c == '\\' || (!quoted && strchr(".()@$; ", c) != NULL))
        dns_printf(o, "\\%c", c);
    else
        dns_printf(o, "%c", c);
}

/*
 * Makes a query message for name in out. Returns the length of the
 * message, or 0 if the name is not valid or out is too small.
 */
DWORD nb_dns_make_query(const struct nb_dns_query *q, const char *name, BYTE *out, DWORD size)
{
    DWORD pos = NB_DNS_HEADER, wire = 0;
    const char *p = name;

    if (size < NB_DNS_HEADER + 270 + 11)
        return 0;
    memset(out, 0, NB_DNS_HEADER);
    dns_put16(out, q->id);
    dns_put16(out + 2, q->recurse ? NB_DNS_F_RD : 0);
    dns_put16(out + 4, 1);
    dns_put16(out + 10, q->edns ? 1 : 0);
    if (strcmp(name, ".") != 0) {
        while (*p != '\0') {
            const char *dot = strchr(p, '.');
            DWORD len = dot != NULL ? (DWORD)(dot - p) : (DWORD)strlen(p);
            if (len == 0 || len > 63)
                return 0;
            wire += len + 1;
            if (wire > 254)
                return 0;
            out[pos++] = (BYTE)len;
            memcpy(out + pos, p, len);
            pos += len;
            p += len;
            if (*p == '.')
                p++;
        }
    }
    out[pos++] = 0;
    dns_put16(out + pos, q->type);
    dns_put16(out + pos + 2, q->qclass);
    pos += 4;
    if (q->edns) {
        out[pos] = 0;
        dns_put16(out + pos + 1, NB_DNS_T_OPT);
        dns_put16(out + pos + 3, q->bufsize);
        dns_put16(out + pos + 5, 0);
        dns_put16(out + pos + 7, q->dnssec ? 0x8000 : 0);
        dns_put16(out + pos + 9, 0);
        pos += 11;
    }
    return pos;
}

/*
 * Reads the header of a message. Returns FALSE if the message is too
 * short.
 */
BOOL nb_dns_read_header(const BYTE *msg, DWORD len, struct nb_dns_header *h)
{
    int i;

    if (len < NB_DNS_HEADER)
        return FALSE;
    h->id = dns_get16(msg);
    h->flags = dns_get16(msg + 2);
    for (i = 0; i < 4; i++)
        h->count[i] = dns_get16(msg + 4 + 2 * i);
    return TRUE;
}

/*
 * Reads a name at *pos in text format, with a dot at the end. Follows
 * compression pointers to earlier positions only. Moves *pos after the
 * name. Returns FALSE if the name is not valid.
 */
BOOL nb_dns_read_name(const BYTE *msg, DWORD len, DWORD *pos, char *out, DWORD size)
{
    struct dns_out o = {out, size, 0};
    DWORD p = *pos, end = 0, wire = 0, limit = *pos;
    BOOL jumped = FALSE;

    out[0] = '\0';
    for (;;) {
        BYTE l;
        DWORD i;
        if (p >= len)
            return FALSE;
        l = msg[p];
        if ((l & 0xC0) == 0xC0) {
            DWORD target;
            if (p + 1 >= len)
                return FALSE;
            target = ((DWORD)(l & 0x3F) << 8) | msg[p + 1];
            if (!jumped) {
                end = p + 2;
                jumped = TRUE;
            }
            /* A pointer must go back. Thus the loop always stops. */
            if (target >= limit)
                return FALSE;
            limit = target;
            p = target;
            continue;
        }
        if ((l & 0xC0) != 0)
            return FALSE;
        p++;
        if (l == 0)
            break;
        wire += l + 1U;
        if (p + l > len || wire > 255)
            return FALSE;
        for (i = 0; i < l; i++)
            dns_put_char(&o, msg[p + i], FALSE);
        dns_printf(&o, ".");
        p += l;
    }
    if (!jumped)
        end = p;
    if (o.n == 0)
        dns_printf(&o, ".");
    if (o.n + 1 >= size)
        return FALSE;
    *pos = end;
    return TRUE;
}

/*
 * Reads one question entry at *pos and moves *pos after it. Returns
 * FALSE if the entry is not valid.
 */
BOOL nb_dns_read_question(const BYTE *msg, DWORD len, DWORD *pos, char *name, WORD *type,
                          WORD *qclass)
{
    if (!nb_dns_read_name(msg, len, pos, name, NB_DNS_MAX_NAME) || *pos + 4 > len)
        return FALSE;
    *type = dns_get16(msg + *pos);
    *qclass = dns_get16(msg + *pos + 2);
    *pos += 4;
    return TRUE;
}

/*
 * Reads one resource record at *pos and moves *pos after it. Returns
 * FALSE if the record is not valid.
 */
BOOL nb_dns_read_rr(const BYTE *msg, DWORD len, DWORD *pos, struct nb_dns_rr *rr)
{
    if (!nb_dns_read_name(msg, len, pos, rr->name, sizeof rr->name) || *pos + 10 > len)
        return FALSE;
    rr->type = dns_get16(msg + *pos);
    rr->rclass = dns_get16(msg + *pos + 2);
    rr->ttl = dns_get32(msg + *pos + 4);
    rr->length = dns_get16(msg + *pos + 8);
    rr->data = *pos + 10;
    if (rr->data + rr->length > len)
        return FALSE;
    *pos = rr->data + rr->length;
    return TRUE;
}

/*
 * Adds the name at *pos to o. The name must stop at or before end.
 * Returns FALSE if the name is not valid.
 */
static BOOL dns_put_name(struct dns_out *o, const BYTE *msg, DWORD len, DWORD *pos, DWORD end)
{
    char name[NB_DNS_MAX_NAME];

    if (!nb_dns_read_name(msg, len, pos, name, sizeof name) || *pos > end)
        return FALSE;
    dns_printf(o, "%s", name);
    return TRUE;
}

/*
 * Adds the character string at *pos to o, in quotes. Returns FALSE if
 * the string goes past end.
 */
static BOOL dns_put_string(struct dns_out *o, const BYTE *msg, DWORD *pos, DWORD end)
{
    DWORD l, i;

    if (*pos >= end || *pos + 1 + msg[*pos] > end)
        return FALSE;
    l = msg[*pos];
    dns_printf(o, "\"");
    for (i = 0; i < l; i++)
        dns_put_char(o, msg[*pos + 1 + i], TRUE);
    dns_printf(o, "\"");
    *pos += 1 + l;
    return TRUE;
}

/*
 * Adds bytes as upper-case hexadecimal to o.
 */
static void dns_put_hex(struct dns_out *o, const BYTE *p, DWORD n)
{
    DWORD i;

    for (i = 0; i < n; i++)
        dns_printf(o, "%02X", p[i]);
}

/*
 * Adds bytes in Base64 (RFC 4648) to o.
 */
static void dns_put_base64(struct dns_out *o, const BYTE *p, DWORD n)
{
    static const char abc[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    DWORD i;

    for (i = 0; i + 2 < n; i += 3) {
        DWORD v = ((DWORD)p[i] << 16) | ((DWORD)p[i + 1] << 8) | p[i + 2];
        dns_printf(o, "%c%c%c%c", abc[v >> 18], abc[(v >> 12) & 63], abc[(v >> 6) & 63],
                   abc[v & 63]);
    }
    if (n - i == 1)
        dns_printf(o, "%c%c==", abc[p[i] >> 2], abc[(p[i] & 3) << 4]);
    else if (n - i == 2)
        dns_printf(o, "%c%c%c=", abc[p[i] >> 2], abc[((p[i] & 3) << 4) | (p[i + 1] >> 4)],
                   abc[(p[i + 1] & 15) << 2]);
}

/*
 * Adds an IPv6 address to o in the short text format of RFC 5952.
 */
static void dns_put_ipv6(struct dns_out *o, const BYTE *a)
{
    int best = -1, best_len = 0, i, run = 0;

    for (i = 0; i < 8; i += run > 0 ? run : 1) {
        run = 0;
        while (i + run < 8 && a[2 * (i + run)] == 0 && a[2 * (i + run) + 1] == 0)
            run++;
        if (run > best_len && run >= 2) {
            best = i;
            best_len = run;
        }
    }
    for (i = 0; i < 8; i++) {
        if (i == best) {
            dns_printf(o, "::");
            i += best_len - 1;
            continue;
        }
        if (i > 0 && i != best + best_len)
            dns_printf(o, ":");
        dns_printf(o, "%x", dns_get16(a + 2 * i));
    }
}

/*
 * Adds a time in seconds since 1970 to o in the RRSIG format
 * YYYYMMDDHHMMSS (UTC).
 */
static void dns_put_sigtime(struct dns_out *o, DWORD secs)
{
    ULARGE_INTEGER u;
    FILETIME ft;
    SYSTEMTIME st;

    u.QuadPart = ((ULONGLONG)secs + 11644473600ULL) * 10000000ULL;
    ft.dwLowDateTime = u.LowPart;
    ft.dwHighDateTime = u.HighPart;
    if (!FileTimeToSystemTime(&ft, &st)) {
        dns_printf(o, "%lu", (unsigned long)secs);
        return;
    }
    dns_printf(o, "%04u%02u%02u%02u%02u%02u", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute,
               st.wSecond);
}

/*
 * Adds the type bit map of an NSEC record (RFC 4034 4.1.2) to o.
 * Returns FALSE if the bit map is not valid.
 */
static BOOL dns_put_bitmap(struct dns_out *o, const BYTE *msg, DWORD pos, DWORD end)
{
    char tbuf[16];

    while (pos < end) {
        DWORD window, n, i;
        if (pos + 2 > end)
            return FALSE;
        window = msg[pos];
        n = msg[pos + 1];
        pos += 2;
        if (n == 0 || n > 32 || pos + n > end)
            return FALSE;
        for (i = 0; i < n * 8; i++)
            if (msg[pos + i / 8] & (0x80 >> (i % 8)))
                dns_printf(o, " %s", nb_dns_type_name((WORD)(window * 256 + i), tbuf));
        pos += n;
    }
    return TRUE;
}

/*
 * Adds the record data of rr to o in zone file format. Returns FALSE
 * if the data does not agree with the type, or if the function does
 * not know the type.
 */
static BOOL dns_put_rdata(struct dns_out *o, const BYTE *msg, DWORD len,
                          const struct nb_dns_rr *rr)
{
    const BYTE *d = msg + rr->data;
    DWORD pos = rr->data, end = rr->data + rr->length, n = rr->length;

    switch (rr->type) {
    case 1: /* A */
        if (n != 4)
            return FALSE;
        dns_printf(o, "%u.%u.%u.%u", d[0], d[1], d[2], d[3]);
        return TRUE;
    case 28: /* AAAA */
        if (n != 16)
            return FALSE;
        dns_put_ipv6(o, d);
        return TRUE;
    case 2: case 5: case 12: case 39: /* NS, CNAME, PTR, DNAME */
        return dns_put_name(o, msg, len, &pos, end) && pos == end;
    case 15: /* MX */
        if (n < 3)
            return FALSE;
        dns_printf(o, "%u ", dns_get16(d));
        pos += 2;
        return dns_put_name(o, msg, len, &pos, end) && pos == end;
    case 6: /* SOA */
        if (!dns_put_name(o, msg, len, &pos, end))
            return FALSE;
        dns_printf(o, " ");
        if (!dns_put_name(o, msg, len, &pos, end) || pos + 20 != end)
            return FALSE;
        dns_printf(o, " %lu %lu %lu %lu %lu", (unsigned long)dns_get32(msg + pos),
                   (unsigned long)dns_get32(msg + pos + 4), (unsigned long)dns_get32(msg + pos + 8),
                   (unsigned long)dns_get32(msg + pos + 12),
                   (unsigned long)dns_get32(msg + pos + 16));
        return TRUE;
    case 16: case 99: case 13: /* TXT, SPF, HINFO */
        if (n == 0)
            return FALSE;
        while (pos < end) {
            if (pos > rr->data)
                dns_printf(o, " ");
            if (!dns_put_string(o, msg, &pos, end))
                return FALSE;
        }
        return TRUE;
    case 33: /* SRV */
        if (n < 7)
            return FALSE;
        dns_printf(o, "%u %u %u ", dns_get16(d), dns_get16(d + 2), dns_get16(d + 4));
        pos += 6;
        return dns_put_name(o, msg, len, &pos, end) && pos == end;
    case 257: /* CAA */
        if (n < 2 || 2U + d[1] > n)
            return FALSE;
        dns_printf(o, "%u ", d[0]);
        for (pos = 0; pos < d[1]; pos++)
            dns_put_char(o, d[2 + pos], FALSE);
        dns_printf(o, " \"");
        for (pos = 2U + d[1]; pos < n; pos++)
            dns_put_char(o, d[pos], TRUE);
        dns_printf(o, "\"");
        return TRUE;
    case 43: /* DS */
        if (n < 5)
            return FALSE;
        dns_printf(o, "%u %u %u ", dns_get16(d), d[2], d[3]);
        dns_put_hex(o, d + 4, n - 4);
        return TRUE;
    case 48: /* DNSKEY */
        if (n < 5)
            return FALSE;
        dns_printf(o, "%u %u %u ", dns_get16(d), d[2], d[3]);
        dns_put_base64(o, d + 4, n - 4);
        return TRUE;
    case 46: { /* RRSIG */
        char tbuf[16];
        if (n < 19)
            return FALSE;
        dns_printf(o, "%s %u %u %lu ", nb_dns_type_name(dns_get16(d), tbuf), d[2], d[3],
                   (unsigned long)dns_get32(d + 4));
        dns_put_sigtime(o, dns_get32(d + 8));
        dns_printf(o, " ");
        dns_put_sigtime(o, dns_get32(d + 12));
        dns_printf(o, " %u ", dns_get16(d + 16));
        pos += 18;
        if (!dns_put_name(o, msg, len, &pos, end))
            return FALSE;
        dns_printf(o, " ");
        dns_put_base64(o, msg + pos, end - pos);
        return TRUE;
    }
    case 47: /* NSEC */
        return dns_put_name(o, msg, len, &pos, end) && dns_put_bitmap(o, msg, pos, end);
    default:
        return FALSE;
    }
}

/*
 * Writes the record data of rr in zone file format. For an unknown type
 * or data that is not valid, writes the generic format of RFC 3597.
 */
void nb_dns_rdata(const BYTE *msg, DWORD len, const struct nb_dns_rr *rr, char *out, DWORD size)
{
    struct dns_out o = {out, size, 0};

    out[0] = '\0';
    if (dns_put_rdata(&o, msg, len, rr))
        return;
    o.n = 0;
    out[0] = '\0';
    dns_printf(&o, "\\# %u ", rr->length);
    dns_put_hex(&o, msg + rr->data, rr->length);
}

/*
 * Gives the name of a record type. For an unknown type, writes
 * "TYPEnnn" in buf (16 bytes) and returns buf.
 */
const char *nb_dns_type_name(WORD type, char *buf)
{
    size_t i;

    for (i = 0; i < sizeof dns_types / sizeof dns_types[0]; i++)
        if (dns_types[i].type == type)
            return dns_types[i].name;
    sprintf(buf, "TYPE%u", type);
    return buf;
}

/*
 * Gives the value of a record type name, or of "TYPEnnn". Returns 0 if
 * the name is not known.
 */
WORD nb_dns_type_value(const char *name)
{
    unsigned long v;
    size_t i;

    for (i = 0; i < sizeof dns_types / sizeof dns_types[0]; i++)
        if (lstrcmpiA(dns_types[i].name, name) == 0)
            return dns_types[i].type;
    if (_strnicmp(name, "TYPE", 4) == 0 && nb_parse_ulong(name + 4, &v) && v > 0 && v < 65536)
        return (WORD)v;
    return 0;
}

/*
 * Gives the name of a class. For an unknown class, writes "CLASSnnn"
 * in buf (16 bytes) and returns buf.
 */
const char *nb_dns_class_name(WORD qclass, char *buf)
{
    size_t i;

    for (i = 0; i < sizeof dns_classes / sizeof dns_classes[0]; i++)
        if (dns_classes[i].qclass == qclass)
            return dns_classes[i].name;
    sprintf(buf, "CLASS%u", qclass);
    return buf;
}

/*
 * Gives the value of a class name, or of "CLASSnnn". Returns 0 if the
 * name is not known.
 */
WORD nb_dns_class_value(const char *name)
{
    unsigned long v;
    size_t i;

    for (i = 0; i < sizeof dns_classes / sizeof dns_classes[0]; i++)
        if (lstrcmpiA(dns_classes[i].name, name) == 0)
            return dns_classes[i].qclass;
    if (_strnicmp(name, "CLASS", 5) == 0 && nb_parse_ulong(name + 5, &v) && v > 0 && v < 65536)
        return (WORD)v;
    return 0;
}

/*
 * Gives the name of a response code. Returns "RCODE" for a code that
 * has no name.
 */
const char *nb_dns_rcode_name(unsigned rcode)
{
    if (rcode < sizeof dns_rcodes / sizeof dns_rcodes[0])
        return dns_rcodes[rcode];
    return rcode == 16 ? "BADVERS" : "RCODE";
}

/*
 * Gives the value of a hexadecimal digit, or -1.
 */
static int dns_hex_digit(char c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    return -1;
}

/*
 * Reads an IPv6 address in text format. Returns FALSE if the text is
 * not an IPv6 address.
 */
static BOOL dns_parse_ipv6(const char *s, BYTE *out)
{
    WORD g[8];
    int n = 0, gap = -1, head, tail, i;

    if (s[0] == ':' && s[1] == ':') {
        gap = 0;
        s += 2;
    }
    while (*s != '\0') {
        unsigned v = 0;
        int d = 0;
        while (d < 4 && dns_hex_digit(*s) >= 0) {
            v = v * 16 + (unsigned)dns_hex_digit(*s++);
            d++;
        }
        if (d == 0 || n == 8)
            return FALSE;
        g[n++] = (WORD)v;
        if (*s == '\0')
            break;
        if (*s++ != ':')
            return FALSE;
        if (*s == ':') {
            if (gap >= 0)
                return FALSE;
            gap = n;
            s++;
        } else if (*s == '\0') {
            return FALSE;
        }
    }
    if ((gap < 0 && n != 8) || (gap >= 0 && n > 7))
        return FALSE;
    memset(out, 0, 16);
    head = gap < 0 ? n : gap;
    tail = n - head;
    for (i = 0; i < head; i++)
        dns_put16(out + 2 * i, g[i]);
    for (i = 0; i < tail; i++)
        dns_put16(out + 2 * (8 - tail + i), g[head + i]);
    return TRUE;
}

/*
 * Makes the reverse lookup name of an IPv4 address (in-addr.arpa) or
 * an IPv6 address (ip6.arpa). Returns FALSE if the text is not an
 * address or out is too small.
 */
BOOL nb_dns_reverse(const char *address, char *out, DWORD size)
{
    struct dns_out o = {out, size, 0};
    unsigned b[4];
    BYTE a6[16];
    char extra;
    int i;

    if (size < 80)
        return FALSE;
    out[0] = '\0';
    if (sscanf(address, "%u.%u.%u.%u%c", &b[0], &b[1], &b[2], &b[3], &extra) == 4 &&
        b[0] < 256 && b[1] < 256 && b[2] < 256 && b[3] < 256) {
        dns_printf(&o, "%u.%u.%u.%u.in-addr.arpa.", b[3], b[2], b[1], b[0]);
        return TRUE;
    }
    if (!dns_parse_ipv6(address, a6))
        return FALSE;
    for (i = 15; i >= 0; i--)
        dns_printf(&o, "%x.%x.", a6[i] & 15, a6[i] >> 4);
    dns_printf(&o, "ip6.arpa.");
    return TRUE;
}

/* IP_ADDR_STRING of the IP Helper API. */
struct dns_ip_string {
    struct dns_ip_string *next;
    char address[16];
    char mask[16];
    DWORD context;
};

/* The start of FIXED_INFO of the IP Helper API. */
struct dns_fixed_info {
    char host[132];
    char domain[132];
    struct dns_ip_string *current;
    struct dns_ip_string list;
};

typedef DWORD(WINAPI *dns_params_fn)(void *, ULONG *);

/*
 * Adds the IPv4 addresses in text to addr, without duplicates. Spaces or
 * commas separate the addresses. Returns the new count.
 */
static DWORD dns_add_list(const char *text, DWORD *addr, DWORD count, DWORD max)
{
    char one[64];

    while (*text != '\0' && count < max) {
        DWORD n = 0, a, i;
        while (*text == ' ' || *text == ',')
            text++;
        while (*text != '\0' && *text != ' ' && *text != ',' && n + 1 < sizeof one)
            one[n++] = *text++;
        one[n] = '\0';
        if (n == 0)
            break;
        a = inet_addr(one);
        if (a == INADDR_NONE || a == 0)
            continue;
        for (i = 0; i < count && addr[i] != a; i++)
            ;
        if (i == count)
            addr[count++] = a;
    }
    return count;
}

/*
 * Adds the NameServer and DhcpNameServer values of a registry key to
 * addr. Returns the new count.
 */
static DWORD dns_add_key(const char *key, DWORD *addr, DWORD count, DWORD max)
{
    static const char *const values[] = {"NameServer", "DhcpNameServer"};
    char text[512];
    int i;

    for (i = 0; i < 2; i++)
        if (nb_reg_string(HKEY_LOCAL_MACHINE, key, values[i], text, sizeof text, KEY_READ))
            count = dns_add_list(text, addr, count, max);
    return count;
}

/*
 * Gets the IPv4 addresses of the DNS servers of Windows, in network
 * byte order. Uses the IP Helper API (Windows 98 and 2000 and later),
 * else the TCP/IP settings in the registry. Returns the number of
 * addresses. Start Windows Sockets first.
 */
DWORD nb_dns_servers(DWORD *addr, DWORD max)
{
    static const char tcpip[] = "SYSTEM\\CurrentControlSet\\Services\\Tcpip\\Parameters";
    dns_params_fn params = (dns_params_fn)(void *)nb_proc("iphlpapi.dll", "GetNetworkParams");
    DWORD count = 0;
    HKEY key;

    if (params != NULL) {
        ULONG size = 0;
        struct dns_fixed_info *info;
        params(NULL, &size);
        info = size >= sizeof *info ? (struct dns_fixed_info *)nb_alloc(size) : NULL;
        if (info != NULL && params(info, &size) == NO_ERROR) {
            const struct dns_ip_string *s;
            for (s = &info->list; s != NULL; s = s->next) {
                char one[17];
                lstrcpynA(one, s->address, sizeof one);
                count = dns_add_list(one, addr, count, max);
            }
        }
        nb_free(info);
        if (count > 0)
            return count;
    }
    count = dns_add_key(tcpip, addr, count, max);
    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE,
                      "SYSTEM\\CurrentControlSet\\Services\\Tcpip\\Parameters\\Interfaces", 0,
                      KEY_READ, &key) == ERROR_SUCCESS) {
        char sub[128], path[300];
        DWORD i;
        for (i = 0; RegEnumKeyA(key, i, sub, sizeof sub) == ERROR_SUCCESS; i++) {
            _snprintf(path, sizeof path, "%s\\Interfaces\\%s", tcpip, sub);
            path[sizeof path - 1] = '\0';
            count = dns_add_key(path, addr, count, max);
        }
        RegCloseKey(key);
    }
    return dns_add_key("System\\CurrentControlSet\\Services\\VxD\\MSTCP", addr, count, max);
}

/*
 * Waits until a read from the socket (or a write, if write is TRUE)
 * can start, or until the tick count reaches deadline. Returns 0 or a Windows
 * Sockets error code.
 */
static int dns_wait(SOCKET s, DWORD deadline, BOOL write)
{
    fd_set set, err;
    struct timeval tv;
    DWORD now = GetTickCount(), left;
    int r;

    left = (long)(deadline - now) > 0 ? deadline - now : 0;
    FD_ZERO(&set);
    FD_SET(s, &set);
    FD_ZERO(&err);
    FD_SET(s, &err);
    tv.tv_sec = (long)(left / 1000);
    tv.tv_usec = (long)(left % 1000) * 1000;
    r = select(0, write ? NULL : &set, write ? &set : NULL, &err, &tv);
    if (r == SOCKET_ERROR)
        return WSAGetLastError();
    if (r == 0)
        return WSAETIMEDOUT;
    return FD_ISSET(s, &set) ? 0 : WSAECONNREFUSED;
}

/*
 * Receives exactly n bytes from a TCP socket before the deadline.
 * Returns 0 or a Windows Sockets error code.
 */
static int dns_recv_all(SOCKET s, BYTE *buf, DWORD n, DWORD deadline)
{
    while (n > 0) {
        int r = dns_wait(s, deadline, FALSE);
        if (r != 0)
            return r;
        r = recv(s, (char *)buf, (int)n, 0);
        if (r == SOCKET_ERROR)
            return WSAGetLastError();
        if (r == 0)
            return WSAECONNRESET;
        buf += r;
        n -= (DWORD)r;
    }
    return 0;
}

/*
 * Sends a query over TCP and receives the answer. Returns 0 or a
 * Windows Sockets error code.
 */
static int dns_tcp(SOCKET s, const struct sockaddr_in *to, const BYTE *query, DWORD qlen,
                   BYTE *answer, DWORD size, DWORD deadline, DWORD *got)
{
    u_long on = 1;
    BYTE head[2], *msg;
    DWORD sent = 0, total;
    int r;

    ioctlsocket(s, FIONBIO, &on);
    if (connect(s, (const struct sockaddr *)to, sizeof *to) == SOCKET_ERROR) {
        r = WSAGetLastError();
        if (r != WSAEWOULDBLOCK)
            return r;
        if ((r = dns_wait(s, deadline, TRUE)) != 0)
            return r;
    }
    total = qlen + 2;
    msg = (BYTE *)nb_alloc(total);
    if (msg == NULL)
        return WSAENOBUFS;
    dns_put16(msg, (WORD)qlen);
    memcpy(msg + 2, query, qlen);
    while (sent < total) {
        if ((r = dns_wait(s, deadline, TRUE)) != 0)
            break;
        r = send(s, (const char *)msg + sent, (int)(total - sent), 0);
        if (r == SOCKET_ERROR) {
            r = WSAGetLastError();
            break;
        }
        sent += (DWORD)r;
        r = 0;
    }
    nb_free(msg);
    if (r != 0)
        return r;
    if ((r = dns_recv_all(s, head, 2, deadline)) != 0)
        return r;
    total = dns_get16(head);
    if (total > size)
        return WSAEMSGSIZE;
    if ((r = dns_recv_all(s, answer, total, deadline)) != 0)
        return r;
    *got = total;
    return 0;
}

/*
 * Sends a query over UDP and receives the answer with the same ID from
 * the same server. Returns 0 or a Windows Sockets error code.
 */
static int dns_udp(SOCKET s, const struct sockaddr_in *to, const BYTE *query, DWORD qlen,
                   BYTE *answer, DWORD size, DWORD deadline, DWORD *got)
{
    if (sendto(s, (const char *)query, (int)qlen, 0, (const struct sockaddr *)to, sizeof *to) ==
        SOCKET_ERROR)
        return WSAGetLastError();
    for (;;) {
        struct sockaddr_in from;
        int flen = sizeof from, r = dns_wait(s, deadline, FALSE);
        if (r != 0)
            return r;
        r = recvfrom(s, (char *)answer, (int)size, 0, (struct sockaddr *)&from, &flen);
        if (r == SOCKET_ERROR) {
            r = WSAGetLastError();
            /* An ICMP port unreachable message from an earlier send. */
            if (r == WSAECONNRESET)
                return WSAECONNREFUSED;
            if (r != WSAEMSGSIZE)
                return r;
            continue;
        }
        if (from.sin_addr.s_addr == to->sin_addr.s_addr && from.sin_port == to->sin_port &&
            r >= 2 && answer[0] == query[0] && answer[1] == query[1]) {
            *got = (DWORD)r;
            return 0;
        }
    }
}

/*
 * Sends a query to a server (IPv4 address in network byte order) and
 * receives the answer in answer. Returns 0 or a Windows Sockets error
 * code, for example WSAETIMEDOUT. Start Windows Sockets first.
 */
int nb_dns_exchange(DWORD server, WORD port, BOOL tcp, const BYTE *query, DWORD qlen, BYTE *answer,
                    DWORD size, DWORD timeout_ms, DWORD *got)
{
    struct sockaddr_in to;
    DWORD deadline = GetTickCount() + timeout_ms;
    SOCKET s;
    int r;

    *got = 0;
    memset(&to, 0, sizeof to);
    to.sin_family = AF_INET;
    to.sin_port = htons(port);
    to.sin_addr.s_addr = server;
    s = socket(AF_INET, tcp ? SOCK_STREAM : SOCK_DGRAM, 0);
    if (s == INVALID_SOCKET)
        return WSAGetLastError();
    if (tcp)
        r = dns_tcp(s, &to, query, qlen, answer, size, deadline, got);
    else
        r = dns_udp(s, &to, query, qlen, answer, size, deadline, got);
    closesocket(s);
    return r;
}
