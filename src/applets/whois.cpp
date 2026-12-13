/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * whois.cpp - The "whois" applet. Looks up the registration record of a
 * domain name or an IP address.
 *
 * The functions are the same as those of Whois.
 *
 * Usage: whois [-v] name [server[:port]]
 *   -v      Follow all referrals. Without -v, the applet follows the
 *           referral of whois.iana.org and stops.
 *   server  The WHOIS server to ask first. The default is
 *           whois.iana.org, which refers to the server of the domain.
 *
 * The protocol is RFC 3912: a TCP connection to port 43, one line of
 * query, and a reply that ends when the server closes the connection.
 * The applet uses Winsock 1.1, which Windows 95 has.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>
#include <winsock.h>

#include "../applet.h"
#include "../lib/nbutil.h"

#define WH_PORT 43
#define WH_TIMEOUT 15 /* Seconds for the connection and for each read. */
#define WH_MAX_REPLY (256 * 1024)
#define WH_MAX_HOPS 4

/*
 * Writes the usage text to standard error.
 */
static void wh_usage(void)
{
    fprintf(stderr, "Usage: whois [-v] name [server[:port]]\n"
                    "  -v  Follow all referrals.\n");
}

/*
 * Waits until the applet can read from the socket (write is FALSE) or
 * write to it (write is TRUE). Returns TRUE if it can, and FALSE on
 * timeout or error.
 */
static BOOL wh_wait(SOCKET s, BOOL write)
{
    fd_set set, ex;
    struct timeval tv;

    FD_ZERO(&set);
    FD_ZERO(&ex);
    FD_SET(s, &set);
    FD_SET(s, &ex);
    tv.tv_sec = WH_TIMEOUT;
    tv.tv_usec = 0;
    if (select(0, write ? NULL : &set, write ? &set : NULL, &ex, &tv) <= 0)
        return FALSE;
    return FD_ISSET(s, &set) && !FD_ISSET(s, &ex);
}

/*
 * Splits "host:port" into host (size bytes) and *port. Without a port,
 * *port is 43. Returns FALSE if the port is not correct.
 */
static BOOL wh_split(const char *text, char *host, size_t size, unsigned short *port)
{
    const char *colon = strrchr(text, ':');
    unsigned long p;
    size_t n;

    *port = WH_PORT;
    n = colon != NULL ? (size_t)(colon - text) : strlen(text);
    if (n == 0 || n >= size)
        return FALSE;
    memcpy(host, text, n);
    host[n] = '\0';
    if (colon != NULL) {
        if (!nb_parse_ulong(colon + 1, &p) || p == 0 || p > 65535UL)
            return FALSE;
        *port = (unsigned short)p;
    }
    return TRUE;
}

/*
 * Sends the query to server and returns the reply in a new buffer that
 * ends with a NUL. The caller releases it with nb_free(). Returns NULL
 * on error, after it writes the reason.
 */
static char *wh_query(const char *server, const char *query)
{
    char host[256], line[512];
    unsigned short port;
    struct sockaddr_in sa;
    unsigned long addr;
    struct hostent *he;
    u_long nb = 1;
    char *reply = NULL;
    size_t len = 0, cap = 0;
    SOCKET s;
    int n;

    if (!wh_split(server, host, sizeof host, &port)) {
        fprintf(stderr, "whois: incorrect server: %s\n", server);
        return NULL;
    }
    addr = inet_addr(host);
    if (addr == INADDR_NONE) {
        he = gethostbyname(host);
        if (he == NULL || he->h_addrtype != AF_INET || he->h_addr_list[0] == NULL) {
            fprintf(stderr, "whois: cannot find the address of %s (error %d)\n", host,
                    WSAGetLastError());
            return NULL;
        }
        memcpy(&addr, he->h_addr_list[0], sizeof addr);
    }
    s = socket(AF_INET, SOCK_STREAM, 0);
    if (s == INVALID_SOCKET) {
        fprintf(stderr, "whois: cannot make a socket (error %d)\n", WSAGetLastError());
        return NULL;
    }
    ioctlsocket(s, FIONBIO, &nb);
    memset(&sa, 0, sizeof sa);
    sa.sin_family = AF_INET;
    sa.sin_port = htons(port);
    sa.sin_addr.s_addr = addr;
    if (connect(s, (struct sockaddr *)&sa, sizeof sa) != 0 &&
        (WSAGetLastError() != WSAEWOULDBLOCK || !wh_wait(s, TRUE))) {
        fprintf(stderr, "whois: cannot connect to %s port %u\n", host, (unsigned)port);
        closesocket(s);
        return NULL;
    }
    _snprintf(line, sizeof line - 1, "%s\r\n", query);
    line[sizeof line - 1] = '\0';
    if (send(s, line, (int)strlen(line), 0) != (int)strlen(line)) {
        fprintf(stderr, "whois: cannot send the query (error %d)\n", WSAGetLastError());
        closesocket(s);
        return NULL;
    }
    for (;;) {
        if (len + 4096 + 1 > cap) {
            void *p;
            if (cap >= WH_MAX_REPLY)
                break;
            cap = cap ? cap * 2 : 16384;
            p = nb_realloc(reply, cap);
            if (p == NULL)
                break;
            reply = (char *)p;
        }
        if (!wh_wait(s, FALSE))
            break;
        n = recv(s, reply + len, 4096, 0);
        if (n <= 0)
            break;
        len += (size_t)n;
    }
    closesocket(s);
    if (reply == NULL)
        return NULL;
    reply[len] = '\0';
    return reply;
}

/*
 * Finds a referral to another WHOIS server in a reply: the value of a
 * "refer:", "whois:" or "Registrar WHOIS Server:" line. Writes it into
 * out (size bytes). Returns FALSE if the reply has no referral.
 */
static BOOL wh_referral(const char *reply, char *out, size_t size)
{
    static const char *const keys[] = {"refer:", "whois:", "Registrar WHOIS Server:",
                                       "ReferralServer:"};
    const char *p = reply;

    while (*p != '\0') {
        const char *end = strchr(p, '\n');
        size_t i;
        if (end == NULL)
            end = p + strlen(p);
        while (p < end && (*p == ' ' || *p == '\t'))
            p++;
        for (i = 0; i < sizeof keys / sizeof keys[0]; i++) {
            size_t kl = strlen(keys[i]);
            if ((size_t)(end - p) > kl && _strnicmp(p, keys[i], kl) == 0) {
                const char *v = p + kl;
                size_t n;
                while (v < end && (*v == ' ' || *v == '\t'))
                    v++;
                /* ARIN writes "whois://host:port". */
                if (_strnicmp(v, "whois://", 8) == 0)
                    v += 8;
                n = (size_t)(end - v);
                while (n > 0 && (v[n - 1] == '\r' || v[n - 1] == ' ' || v[n - 1] == '/'))
                    n--;
                if (n > 0 && n < size) {
                    memcpy(out, v, n);
                    out[n] = '\0';
                    return TRUE;
                }
            }
        }
        p = *end != '\0' ? end + 1 : end;
    }
    return FALSE;
}

/*
 * Entry function of the "whois" applet.
 */
int nb_applet_whois(int argc, char **argv)
{
    struct nb_getopt st;
    WSADATA wsa;
    char server[256], next[256];
    const char *name;
    BOOL follow_all = FALSE;
    int c, hop, rc = 0;

    memset(&st, 0, sizeof st);
    while ((c = nb_getopt(argc, argv, "v", &st)) != -1) {
        switch (c) {
        case 'v': follow_all = TRUE; break;
        default:
            wh_usage();
            return 2;
        }
    }
    if (st.index >= argc || argc - st.index > 2) {
        wh_usage();
        return 2;
    }
    name = argv[st.index];
    lstrcpynA(server, st.index + 1 < argc ? argv[st.index + 1] : "whois.iana.org",
              sizeof server);
    if (WSAStartup(MAKEWORD(1, 1), &wsa) != 0) {
        fprintf(stderr, "whois: cannot start Winsock\n");
        return 1;
    }
    for (hop = 0; hop < WH_MAX_HOPS; hop++) {
        char *reply;

        printf("Connecting to %s...\n\n", server);
        reply = wh_query(server, name);
        if (reply == NULL) {
            rc = 1;
            break;
        }
        fputs(reply, stdout);
        if (reply[0] != '\0' && reply[strlen(reply) - 1] != '\n')
            fputc('\n', stdout);
        /* Follow the referral of the first server; with -v, all of them. */
        if ((hop > 0 && !follow_all) || !wh_referral(reply, next, sizeof next) ||
            lstrcmpiA(next, server) == 0) {
            nb_free(reply);
            break;
        }
        nb_free(reply);
        printf("\n");
        lstrcpynA(server, next, sizeof server);
    }
    WSACleanup();
    return rc;
}
