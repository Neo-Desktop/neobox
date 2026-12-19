/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * dig.cpp - The "dig" applet. Asks a DNS server for records and shows
 * the full answer, as dig does on Linux.
 *
 * Usage: dig [@server] [-t type] [-c class] [-x address] [-p port]
 *            [+option ...] [name] [type] [class]
 *   @server  The DNS server: an IPv4 address or a host name. The
 *            default is the DNS servers of Windows.
 *   -t       The record type, for example A, MX or TXT. The default is
 *            A (NS for the root name ".").
 *   -c       The class: IN, CH, HS or ANY. The default is IN.
 *   -x       Reverse lookup of an IPv4 or IPv6 address (type PTR).
 *   -p       The server port. The default is 53.
 *   +short          Shows only the record data of the answer.
 *   +[no]tcp        Uses TCP (+vc is the same).
 *   +[no]recurse    Asks for recursion (the default is yes).
 *   +[no]edns       Adds an EDNS OPT record (the default is yes).
 *   +[no]dnssec     Asks for DNSSEC records.
 *   +bufsize=N      The EDNS UDP size. The default is 1232.
 *   +time=N         Waits N seconds for each try. The default is 5.
 *   +tries=N        Tries N times for each server. The default is 3.
 *   +retry=N        Tries N + 1 times for each server.
 *   +[no]all, +[no]cmd, +[no]comments, +[no]question, +[no]answer,
 *   +[no]authority, +[no]additional, +[no]stats
 *                   Shows or hides parts of the output.
 *
 * The applet makes the DNS messages itself and uses only Windows
 * Sockets 1.1. Thus it operates on Windows 95 and later. It does not
 * use the hosts file or the DNS cache of Windows.
 *
 * Exit codes: 0 an answer arrived (also NXDOMAIN), 1 an error,
 * 2 incorrect options, 9 no server answered.
 */
#include <winsock.h>
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbdns.h"
#include "../lib/nbutil.h"

#define DG_CMD 0x01
#define DG_COMMENTS 0x02
#define DG_QUESTION 0x04
#define DG_ANSWER 0x08
#define DG_AUTHORITY 0x10
#define DG_ADDITIONAL 0x20
#define DG_STATS 0x40
#define DG_ALL 0x7F

/* The settings of one dig run. */
struct dg_settings {
    struct nb_dns_query q;  /* The query options. */
    const char *server;     /* @server, or NULL. */
    char name[NB_DNS_MAX_NAME]; /* The name to look up. */
    unsigned long port;     /* The server port. */
    unsigned long timeout;  /* Seconds for each try. */
    unsigned long tries;    /* Tries for each server. */
    unsigned show;          /* DG_* parts of the output. */
    BOOL tcp;               /* Use TCP. */
    BOOL brief;             /* +short. */
};

/* The +options that switch a part of the output or a query flag. */
static const struct {
    const char *name;  /* The option name without "no". */
    unsigned show;     /* DG_* bits, or 0 for a query flag. */
    int flag;          /* 1 tcp, 2 recurse, 3 edns, 4 dnssec, 5 short. */
} dg_switches[] = {
    {"all", DG_ALL, 0},           {"cmd", DG_CMD, 0},
    {"comments", DG_COMMENTS, 0}, {"question", DG_QUESTION, 0},
    {"answer", DG_ANSWER, 0},     {"authority", DG_AUTHORITY, 0},
    {"additional", DG_ADDITIONAL, 0}, {"stats", DG_STATS, 0},
    {"tcp", 0, 1},                {"vc", 0, 1},
    {"recurse", 0, 2},            {"rec", 0, 2},
    {"edns", 0, 3},               {"dnssec", 0, 4},
    {"short", 0, 5},
};

/*
 * Writes the usage text to standard error.
 */
static void dg_usage(void)
{
    fprintf(stderr,
            "Usage: dig [@server] [-t type] [-c class] [-x address] [-p port]\n"
            "           [+option ...] [name] [type] [class]\n"
            "  +short  +[no]tcp  +[no]recurse  +[no]edns  +[no]dnssec  +bufsize=N\n"
            "  +time=N  +tries=N  +retry=N  +[no]all  +[no]cmd  +[no]comments\n"
            "  +[no]question  +[no]answer  +[no]authority  +[no]additional  +[no]stats\n");
}

/*
 * Applies one +option to s. Returns FALSE if the option is not known
 * or its value is not valid.
 */
static BOOL dg_plus(struct dg_settings *s, const char *opt)
{
    unsigned long v;
    BOOL on = TRUE;
    size_t i;

    if (_strnicmp(opt, "time=", 5) == 0)
        return nb_parse_ulong(opt + 5, &s->timeout) && s->timeout >= 1 && s->timeout <= 300;
    if (_strnicmp(opt, "tries=", 6) == 0)
        return nb_parse_ulong(opt + 6, &s->tries) && s->tries >= 1 && s->tries <= 100;
    if (_strnicmp(opt, "retry=", 6) == 0) {
        if (!nb_parse_ulong(opt + 6, &v) || v > 99)
            return FALSE;
        s->tries = v + 1;
        return TRUE;
    }
    if (_strnicmp(opt, "bufsize=", 8) == 0) {
        if (!nb_parse_ulong(opt + 8, &v) || v < 512 || v > NB_DNS_UDP_SIZE)
            return FALSE;
        s->q.bufsize = (WORD)v;
        return TRUE;
    }
    if (_strnicmp(opt, "no", 2) == 0) {
        on = FALSE;
        opt += 2;
    }
    for (i = 0; i < sizeof dg_switches / sizeof dg_switches[0]; i++) {
        if (lstrcmpiA(opt, dg_switches[i].name) != 0)
            continue;
        if (dg_switches[i].show != 0)
            s->show = on ? (s->show | dg_switches[i].show) : (s->show & ~dg_switches[i].show);
        switch (dg_switches[i].flag) {
        case 1: s->tcp = on; break;
        case 2: s->q.recurse = on; break;
        case 3: s->q.edns = on; break;
        case 4: s->q.dnssec = on; if (on) s->q.edns = TRUE; break;
        case 5: s->brief = on; break;
        default: break;
        }
        return TRUE;
    }
    return FALSE;
}

/*
 * Reads the command line into s. Returns FALSE if it is not valid.
 */
static BOOL dg_parse(struct dg_settings *s, int argc, char **argv)
{
    BOOL have_name = FALSE, have_type = FALSE, have_class = FALSE;
    int i;

    for (i = 1; i < argc; i++) {
        const char *a = argv[i];
        WORD v;
        if (a[0] == '@' && a[1] != '\0') {
            s->server = a + 1;
        } else if (a[0] == '+') {
            if (!dg_plus(s, a + 1)) {
                fprintf(stderr, "dig: unknown option %s\n", a);
                return FALSE;
            }
        } else if (a[0] == '-' && a[1] != '\0' && a[2] == '\0') {
            const char *val = i + 1 < argc ? argv[i + 1] : NULL;
            if (val == NULL)
                return FALSE;
            i++;
            switch (a[1]) {
            case 't':
                if ((s->q.type = nb_dns_type_value(val)) == 0)
                    return FALSE;
                have_type = TRUE;
                break;
            case 'c':
                if ((s->q.qclass = nb_dns_class_value(val)) == 0)
                    return FALSE;
                have_class = TRUE;
                break;
            case 'p':
                if (!nb_parse_ulong(val, &s->port) || s->port == 0 || s->port > 65535)
                    return FALSE;
                break;
            case 'x':
                if (!nb_dns_reverse(val, s->name, sizeof s->name)) {
                    fprintf(stderr, "dig: %s is not an IP address\n", val);
                    return FALSE;
                }
                have_name = TRUE;
                if (!have_type)
                    s->q.type = NB_DNS_T_PTR;
                have_type = TRUE;
                break;
            default:
                return FALSE;
            }
        } else if (a[0] == '-') {
            return FALSE;
        } else if (!have_type && have_name && (v = nb_dns_type_value(a)) != 0) {
            s->q.type = v;
            have_type = TRUE;
        } else if (!have_class && have_name && (v = nb_dns_class_value(a)) != 0) {
            s->q.qclass = v;
            have_class = TRUE;
        } else if (!have_name) {
            lstrcpynA(s->name, a, sizeof s->name);
            have_name = TRUE;
        } else {
            return FALSE;
        }
    }
    if (!have_name) {
        lstrcpyA(s->name, ".");
        if (!have_type)
            s->q.type = NB_DNS_T_NS;
    }
    return TRUE;
}

/*
 * Finds the IPv4 address of the @server text. Returns INADDR_NONE if
 * the name is not found.
 */
static DWORD dg_resolve(const char *host)
{
    struct hostent *he;
    DWORD a = inet_addr(host);

    if (a != INADDR_NONE)
        return a;
    he = gethostbyname(host);
    if (he == NULL || he->h_length != 4)
        return INADDR_NONE;
    memcpy(&a, he->h_addr_list[0], 4);
    return a;
}

/*
 * Writes one resource record line. In +short mode, writes only the
 * record data.
 */
static void dg_print_rr(const BYTE *msg, DWORD len, const struct nb_dns_rr *rr, BOOL brief)
{
    char data[8192], tbuf[16], cbuf[16];

    nb_dns_rdata(msg, len, rr, data, sizeof data);
    if (brief) {
        printf("%s\n", data);
        return;
    }
    printf("%-31s %-7lu %-4s %-6s %s\n", rr->name, (unsigned long)rr->ttl,
           nb_dns_class_name(rr->rclass, cbuf), nb_dns_type_name(rr->type, tbuf), data);
}

/*
 * Writes the EDNS pseudo-section of an OPT record.
 */
static void dg_print_opt(const struct nb_dns_rr *rr)
{
    printf(";; OPT PSEUDOSECTION:\n; EDNS: version: %lu, flags:%s; udp: %u\n",
           (unsigned long)((rr->ttl >> 16) & 0xFF), (rr->ttl & 0x8000) ? " do" : "", rr->rclass);
}

/*
 * Writes the header lines of an answer.
 */
static void dg_print_header(const struct nb_dns_header *h, unsigned rcode)
{
    static const char *const opcodes[] = {"QUERY", "IQUERY", "STATUS", "OPCODE3", "NOTIFY",
                                          "UPDATE"};
    static const struct {
        WORD bit;
        const char *name;
    } flags[] = {{NB_DNS_F_QR, "qr"}, {NB_DNS_F_AA, "aa"}, {NB_DNS_F_TC, "tc"},
                 {NB_DNS_F_RD, "rd"}, {NB_DNS_F_RA, "ra"}, {NB_DNS_F_AD, "ad"},
                 {NB_DNS_F_CD, "cd"}};
    unsigned op = (h->flags >> 11) & 15;
    size_t i;

    printf(";; Got answer:\n;; ->>HEADER<<- opcode: %s, status: %s, id: %u\n;; flags:",
           op < 6 ? opcodes[op] : "OPCODE", nb_dns_rcode_name(rcode), h->id);
    for (i = 0; i < sizeof flags / sizeof flags[0]; i++)
        if (h->flags & flags[i].bit)
            printf(" %s", flags[i].name);
    printf("; QUERY: %u, ANSWER: %u, AUTHORITY: %u, ADDITIONAL: %u\n", h->count[0], h->count[1],
           h->count[2], h->count[3]);
}

/*
 * Writes the sections of an answer as s->show selects. Returns FALSE
 * if the message is not valid.
 */
static BOOL dg_print(const struct dg_settings *s, const BYTE *msg, DWORD len)
{
    static const char *const titles[] = {"ANSWER", "AUTHORITY", "ADDITIONAL"};
    static const unsigned parts[] = {DG_ANSWER, DG_AUTHORITY, DG_ADDITIONAL};
    struct nb_dns_header h;
    struct nb_dns_rr rr, opt;
    char qname[NB_DNS_MAX_NAME], tbuf[16], cbuf[16];
    BOOL have_opt = FALSE;
    DWORD pos = NB_DNS_HEADER, i;
    unsigned rcode;
    WORD qtype, qclass;
    int sec;

    if (!nb_dns_read_header(msg, len, &h))
        return FALSE;
    rcode = h.flags & 15;
    /* Find the OPT record first: it gives the high bits of the
       response code, and dig shows it before the question. */
    {
        DWORD p = pos;
        for (i = 0; i < h.count[0]; i++)
            if (!nb_dns_read_question(msg, len, &p, qname, &qtype, &qclass))
                return FALSE;
        for (i = 0; i < (DWORD)h.count[1] + h.count[2] + h.count[3]; i++) {
            if (!nb_dns_read_rr(msg, len, &p, &rr))
                return FALSE;
            if (rr.type == NB_DNS_T_OPT) {
                rcode |= (unsigned)(rr.ttl >> 24) << 4;
                opt = rr;
                have_opt = TRUE;
            }
        }
    }
    if (!s->brief && (s->show & DG_COMMENTS)) {
        dg_print_header(&h, rcode);
        if (have_opt) {
            printf("\n");
            dg_print_opt(&opt);
        }
    }
    for (i = 0; i < h.count[0]; i++) {
        nb_dns_read_question(msg, len, &pos, qname, &qtype, &qclass);
        if (s->brief || !(s->show & DG_QUESTION))
            continue;
        if (i == 0 && (s->show & DG_COMMENTS))
            printf("\n;; QUESTION SECTION:\n");
        printf(";%-30s %-7s %-4s %s\n", qname, "", nb_dns_class_name(qclass, cbuf),
               nb_dns_type_name(qtype, tbuf));
    }
    for (sec = 0; sec < 3; sec++) {
        BOOL shown = !s->brief && (s->show & parts[sec]);
        BOOL title = FALSE;
        for (i = 0; i < h.count[sec + 1]; i++) {
            nb_dns_read_rr(msg, len, &pos, &rr);
            if (rr.type == NB_DNS_T_OPT)
                continue;
            if (s->brief && sec == 0) {
                dg_print_rr(msg, len, &rr, TRUE);
                continue;
            }
            if (!shown)
                continue;
            if (!title && (s->show & DG_COMMENTS))
                printf("\n;; %s SECTION:\n", titles[sec]);
            title = TRUE;
            dg_print_rr(msg, len, &rr, FALSE);
        }
    }
    return TRUE;
}

/*
 * Writes the statistics lines after an answer.
 */
static void dg_print_stats(const struct dg_settings *s, DWORD server, DWORD ms, DWORD size)
{
    const BYTE *a = (const BYTE *)&server;
    SYSTEMTIME st;

    GetLocalTime(&st);
    printf("\n;; Query time: %lu msec\n", (unsigned long)ms);
    printf(";; SERVER: %u.%u.%u.%u#%lu(%s) (%s)\n", a[0], a[1], a[2], a[3], s->port,
           s->server != NULL ? s->server : "default", s->tcp ? "TCP" : "UDP");
    printf(";; WHEN: %04u-%02u-%02u %02u:%02u:%02u\n", st.wYear, st.wMonth, st.wDay, st.wHour,
           st.wMinute, st.wSecond);
    printf(";; MSG SIZE  rcvd: %lu\n\n", (unsigned long)size);
}

/*
 * Sends the query to each server in turn until one answers. Retries
 * over TCP if the UDP answer has the TC (truncated) flag. Returns 0 if an answer
 * arrived, else a Windows Sockets error code.
 */
static int dg_ask(struct dg_settings *s, const DWORD *servers, DWORD count, const BYTE *query,
                  DWORD qlen, BYTE *answer, DWORD *got, DWORD *used, DWORD *ms)
{
    int err = WSAETIMEDOUT;
    DWORD i, t;

    for (i = 0; i < count; i++) {
        for (t = 0; t < s->tries; t++) {
            DWORD start = GetTickCount();
            err = nb_dns_exchange(servers[i], (WORD)s->port, s->tcp, query, qlen, answer,
                                  s->tcp ? 65535 : NB_DNS_UDP_SIZE, s->timeout * 1000, got);
            if (err == 0 && !s->tcp && *got >= 4 && (answer[2] & (NB_DNS_F_TC >> 8))) {
                if (!s->brief)
                    printf(";; Truncated, retrying in TCP mode.\n");
                s->tcp = TRUE;
                start = GetTickCount();
                err = nb_dns_exchange(servers[i], (WORD)s->port, TRUE, query, qlen, answer,
                                      65535, s->timeout * 1000, got);
            }
            *ms = GetTickCount() - start;
            if (err == 0) {
                *used = servers[i];
                return 0;
            }
            if (err != WSAETIMEDOUT)
                break;
        }
    }
    return err;
}

/*
 * Entry function of the "dig" applet.
 */
int nb_applet_dig(int argc, char **argv)
{
    struct dg_settings s;
    DWORD servers[NB_DNS_MAX_SERVERS], count = 0, qlen, got = 0, used = 0, ms = 0;
    BYTE query[600], *answer;
    WSADATA wsa;
    int err, i, rc;

    memset(&s, 0, sizeof s);
    s.q.type = NB_DNS_T_A;
    s.q.qclass = NB_DNS_C_IN;
    s.q.recurse = TRUE;
    s.q.edns = TRUE;
    s.q.bufsize = 1232;
    s.port = 53;
    s.timeout = 5;
    s.tries = 3;
    s.show = DG_ALL;
    if (!dg_parse(&s, argc, argv)) {
        dg_usage();
        return 2;
    }
    s.q.id = (WORD)(GetTickCount() ^ (GetCurrentProcessId() << 7));
    qlen = nb_dns_make_query(&s.q, s.name, query, sizeof query);
    if (qlen == 0) {
        fprintf(stderr, "dig: '%s' is not a valid DNS name\n", s.name);
        return 2;
    }
    if (WSAStartup(MAKEWORD(1, 1), &wsa) != 0) {
        fprintf(stderr, "dig: Windows Sockets is not available\n");
        return 1;
    }
    if (s.server != NULL) {
        servers[0] = dg_resolve(s.server);
        if (servers[0] == INADDR_NONE) {
            fprintf(stderr, "dig: cannot find the server %s\n", s.server);
            WSACleanup();
            return 1;
        }
        count = 1;
    } else {
        count = nb_dns_servers(servers, NB_DNS_MAX_SERVERS);
        if (count == 0) {
            fprintf(stderr, "dig: Windows has no DNS server; use @server\n");
            WSACleanup();
            return 1;
        }
    }
    if (!s.brief && (s.show & DG_CMD)) {
        printf("\n; <<>> neobox dig <<>>");
        for (i = 1; i < argc; i++)
            printf(" %s", argv[i]);
        printf("\n;; global options: +cmd\n");
    }
    answer = (BYTE *)nb_alloc(65536);
    if (answer == NULL) {
        fprintf(stderr, "dig: not sufficient memory\n");
        WSACleanup();
        return 1;
    }
    err = dg_ask(&s, servers, count, query, qlen, answer, &got, &used, &ms);
    if (err != 0) {
        if (err == WSAETIMEDOUT)
            printf(";; connection timed out; no servers could be reached\n");
        else
            printf(";; communications error: Windows Sockets error %d\n", err);
        rc = 9;
    } else if (!dg_print(&s, answer, got)) {
        printf(";; Warning: the message from the server is not valid\n");
        rc = 1;
    } else {
        if (!s.brief && (s.show & DG_STATS))
            dg_print_stats(&s, used, ms, got);
        rc = 0;
    }
    nb_free(answer);
    WSACleanup();
    return rc;
}
