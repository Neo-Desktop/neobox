/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * nc.cpp - The "nc" applet (netcat). Connects to a TCP or UDP port, or
 * listens on one, and copies standard input to the network and the
 * network to standard output. It can also test which ports are open.
 *
 * Usage: nc [-u] [-v] [-n] [-w seconds] [-s address] host port
 *        nc -l [-u] [-k] [-v] [-s address] [-p] port
 *        nc -z [-v] [-n] [-w seconds] host port[-port]
 *   -l  Listen for a connection on the port, then copy the data.
 *   -k  With -l: after a connection closes, listen again.
 *   -u  Use UDP instead of TCP.
 *   -z  Only test if the ports are open (TCP). Send no data.
 *   -v  Write the connection events to standard error.
 *   -n  Do not look up names: the host must be an IPv4 address.
 *   -w  Stop a connection attempt, or an idle connection, after this
 *       number of seconds.
 *   -s  Use this local address.
 *   -p  The local port (with -l, the same as the port operand).
 *
 * When standard input ends, nc closes its sending side and goes on
 * receiving until the other side closes. nc does not run programs for
 * the network (there is no -e option).
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>
#include <winsock.h>

#include "../applet.h"
#include "../lib/nbutil.h"

#define NC_BUFFER 16384

/* The options and the connection state. */
static struct {
    BOOL listen, keep, udp, zero, verbose, numeric;
    unsigned long wait_s;
    const char *source;
    SOCKET s;
    struct sockaddr_in peer; /* For UDP: the address to send to. */
    BOOL have_peer;
    volatile LONG done;
} nc;

/*
 * Writes a message to standard error if -v is on.
 */
static void nc_say(const char *text, const struct sockaddr_in *a)
{
    if (nc.verbose)
        fprintf(stderr, "nc: %s %s:%u\n", text, inet_ntoa(a->sin_addr), ntohs(a->sin_port));
}

/*
 * Finds the IPv4 address of host. Returns INADDR_NONE if it cannot.
 */
static unsigned long nc_resolve(const char *host)
{
    unsigned long a = inet_addr(host);
    struct hostent *he;

    if (a != INADDR_NONE || nc.numeric)
        return a;
    he = gethostbyname(host);
    if (he == NULL || he->h_addrtype != AF_INET || he->h_addr_list[0] == NULL)
        return INADDR_NONE;
    memcpy(&a, he->h_addr_list[0], sizeof a);
    return a;
}

/*
 * Binds the socket s to the local address of -s and the port port.
 * Returns FALSE on failure.
 */
static BOOL nc_bind(SOCKET s, unsigned short port)
{
    struct sockaddr_in a;

    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_port = htons(port);
    a.sin_addr.s_addr = INADDR_ANY;
    if (nc.source != NULL && (a.sin_addr.s_addr = nc_resolve(nc.source)) == INADDR_NONE)
        return FALSE;
    if (port == 0 && nc.source == NULL)
        return TRUE;
    return bind(s, (struct sockaddr *)&a, sizeof a) == 0;
}

/*
 * Connects the TCP socket s to a, with the -w time-out. Returns TRUE
 * on success.
 */
static BOOL nc_connect(SOCKET s, const struct sockaddr_in *a)
{
    u_long nonblock = 1;
    fd_set wr, ex;
    struct timeval tv;
    int rc;

    if (nc.wait_s == 0)
        return connect(s, (const struct sockaddr *)a, sizeof *a) == 0;
    ioctlsocket(s, FIONBIO, &nonblock);
    rc = connect(s, (const struct sockaddr *)a, sizeof *a);
    if (rc != 0 && WSAGetLastError() != WSAEWOULDBLOCK)
        return FALSE;
    if (rc != 0) {
        FD_ZERO(&wr);
        FD_ZERO(&ex);
        FD_SET(s, &wr);
        FD_SET(s, &ex);
        tv.tv_sec = (long)nc.wait_s;
        tv.tv_usec = 0;
        if (select(0, NULL, &wr, &ex, &tv) <= 0 || FD_ISSET(s, &ex) || !FD_ISSET(s, &wr))
            return FALSE;
    }
    nonblock = 0;
    ioctlsocket(s, FIONBIO, &nonblock);
    return TRUE;
}

/*
 * Thread function: copies standard input to the socket until the input
 * ends. Then closes the sending side of a TCP connection.
 */
static DWORD WINAPI nc_stdin_thread(LPVOID unused)
{
    static char buf[NC_BUFFER];
    HANDLE in = GetStdHandle(STD_INPUT_HANDLE);
    DWORD got;

    (void)unused;
    while (!nc.done && ReadFile(in, buf, sizeof buf, &got, NULL) && got > 0) {
        int sent;
        if (nc.udp) {
            if (!nc.have_peer)
                continue; /* A listener learns the peer from the first packet. */
            sent = sendto(nc.s, buf, (int)got, 0, (struct sockaddr *)&nc.peer, sizeof nc.peer);
        } else {
            DWORD off = 0;
            sent = 0;
            while (off < got && (sent = send(nc.s, buf + off, (int)(got - off), 0)) > 0)
                off += (DWORD)sent;
        }
        if (sent <= 0)
            break;
    }
    if (!nc.udp)
        shutdown(nc.s, 1); /* SD_SEND */
    return 0;
}

/*
 * Copies the socket to standard output until the other side closes,
 * or until the -w idle time ends. Starts the thread for standard input
 * first. Returns TRUE if the copy ended without an error.
 */
static BOOL nc_relay(void)
{
    static char buf[NC_BUFFER];
    HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
    HANDLE thread;
    DWORD tid, done;
    BOOL ok = TRUE;

    nc.done = 0;
    thread = CreateThread(NULL, 0, nc_stdin_thread, NULL, 0, &tid);
    for (;;) {
        int got;
        if (nc.wait_s > 0) {
            fd_set rd;
            struct timeval tv;
            FD_ZERO(&rd);
            FD_SET(nc.s, &rd);
            tv.tv_sec = (long)nc.wait_s;
            tv.tv_usec = 0;
            if (select(0, &rd, NULL, NULL, &tv) <= 0)
                break; /* Idle for the -w time. */
        }
        if (nc.udp) {
            struct sockaddr_in from;
            int flen = sizeof from;
            got = recvfrom(nc.s, buf, sizeof buf, 0, (struct sockaddr *)&from, &flen);
            if (got > 0 && !nc.have_peer) {
                nc.peer = from;
                nc.have_peer = TRUE;
                nc_say("packet from", &from);
            }
        } else {
            got = recv(nc.s, buf, sizeof buf, 0);
        }
        if (got == 0)
            break;
        if (got < 0) {
            /* UDP gives an error for a closed port; go on. */
            if (nc.udp && WSAGetLastError() == WSAECONNRESET)
                continue;
            ok = FALSE;
            break;
        }
        WriteFile(out, buf, (DWORD)got, &done, NULL);
    }
    nc.done = 1;
    /* The input thread can wait in ReadFile; do not wait for it. */
    if (thread != NULL)
        CloseHandle(thread);
    return ok;
}

/*
 * Tests the TCP ports from first to last on the address addr. Returns
 * the exit code: 0 if one or more ports are open.
 */
static int nc_scan(unsigned long addr, const char *host, unsigned long first, unsigned long last)
{
    unsigned long port;
    int open = 0;

    for (port = first; port <= last; port++) {
        struct sockaddr_in a;
        SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        BOOL ok;

        if (s == INVALID_SOCKET)
            return 1;
        memset(&a, 0, sizeof a);
        a.sin_family = AF_INET;
        a.sin_port = htons((u_short)port);
        a.sin_addr.s_addr = addr;
        ok = nc_connect(s, &a);
        closesocket(s);
        if (ok) {
            printf("Connection to %s port %lu [tcp] succeeded!\n", host, port);
            open++;
        } else if (nc.verbose) {
            fprintf(stderr, "nc: connect to %s port %lu (tcp) failed\n", host, port);
        }
    }
    return open > 0 ? 0 : 1;
}

/*
 * Parses "port" or "first-last". Returns FALSE if the text is not
 * correct.
 */
static BOOL nc_ports(const char *text, unsigned long *first, unsigned long *last)
{
    char buf[32];
    char *dash;

    lstrcpynA(buf, text, sizeof buf);
    dash = strchr(buf, '-');
    if (dash != NULL)
        *dash++ = '\0';
    if (!nb_parse_ulong(buf, first) || *first == 0 || *first > 65535)
        return FALSE;
    *last = *first;
    if (dash != NULL && (!nb_parse_ulong(dash, last) || *last < *first || *last > 65535))
        return FALSE;
    return TRUE;
}

/*
 * Listens on the port and copies the data of each connection. Returns
 * the exit code.
 */
static int nc_listen(unsigned long port)
{
    SOCKET ls = socket(AF_INET, nc.udp ? SOCK_DGRAM : SOCK_STREAM,
                       nc.udp ? IPPROTO_UDP : IPPROTO_TCP);
    BOOL on = TRUE;

    if (ls == INVALID_SOCKET)
        return 1;
    setsockopt(ls, SOL_SOCKET, SO_REUSEADDR, (const char *)&on, sizeof on);
    if (!nc_bind(ls, (unsigned short)port) && !(nc.source == NULL && port == 0)) {
        fprintf(stderr, "nc: cannot listen on port %lu (error %d)\n", port, WSAGetLastError());
        closesocket(ls);
        return 1;
    }
    if (nc.source == NULL) {
        struct sockaddr_in a;
        memset(&a, 0, sizeof a);
        a.sin_family = AF_INET;
        a.sin_port = htons((u_short)port);
        if (bind(ls, (struct sockaddr *)&a, sizeof a) != 0) {
            fprintf(stderr, "nc: cannot listen on port %lu (error %d)\n", port,
                    WSAGetLastError());
            closesocket(ls);
            return 1;
        }
    }
    if (nc.udp) {
        nc.s = ls;
        if (nc.verbose)
            fprintf(stderr, "nc: listening on UDP port %lu\n", port);
        nc_relay();
        closesocket(ls);
        return 0;
    }
    if (listen(ls, 1) != 0) {
        closesocket(ls);
        return 1;
    }
    if (nc.verbose)
        fprintf(stderr, "nc: listening on TCP port %lu\n", port);
    do {
        struct sockaddr_in from;
        int flen = sizeof from;
        nc.s = accept(ls, (struct sockaddr *)&from, &flen);
        if (nc.s == INVALID_SOCKET)
            break;
        nc_say("connection from", &from);
        nc_relay();
        closesocket(nc.s);
    } while (nc.keep);
    closesocket(ls);
    return 0;
}

/*
 * Entry function of the "nc" applet.
 */
int nb_applet_nc(int argc, char **argv)
{
    struct nb_getopt go;
    unsigned long lport = 0, first = 0, last = 0, n, addr;
    BOOL bad = FALSE;
    WSADATA wsa;
    struct sockaddr_in a;
    int c, rc = 0;

    memset(&go, 0, sizeof go);
    memset(&nc, 0, sizeof nc);
    while ((c = nb_getopt(argc, argv, "lkuzvnw:s:p:", &go)) != -1) {
        switch (c) {
        case 'l': nc.listen = TRUE; break;
        case 'k': nc.keep = TRUE; break;
        case 'u': nc.udp = TRUE; break;
        case 'z': nc.zero = TRUE; break;
        case 'v': nc.verbose = TRUE; break;
        case 'n': nc.numeric = TRUE; break;
        case 'w': bad = !nb_parse_ulong(go.arg, &nc.wait_s) || bad; break;
        case 's': nc.source = go.arg; break;
        case 'p':
            bad = !nb_parse_ulong(go.arg, &lport) || lport == 0 || lport > 65535 || bad;
            break;
        default: bad = TRUE; break;
        }
    }
    if (nc.listen) {
        if (go.index < argc && (go.index + 1 != argc || !nb_parse_ulong(argv[go.index], &n) ||
                                n == 0 || n > 65535))
            bad = TRUE;
        else if (go.index < argc)
            lport = n;
        if (lport == 0 || nc.zero)
            bad = TRUE;
    } else if (go.index + 2 != argc || !nc_ports(argv[go.index + 1], &first, &last) ||
               (first != last && !nc.zero) || nc.keep) {
        bad = TRUE;
    }
    if (bad) {
        fprintf(stderr, "Usage: nc [-u] [-v] [-n] [-w seconds] [-s address] host port\n"
                        "       nc -l [-u] [-k] [-v] [-s address] [-p] port\n"
                        "       nc -z [-v] [-n] [-w seconds] host port[-port]\n");
        return 2;
    }
    if (WSAStartup(MAKEWORD(1, 1), &wsa) != 0) {
        fprintf(stderr, "nc: Winsock is not available\n");
        return 1;
    }
    if (nc.listen) {
        rc = nc_listen(lport);
        WSACleanup();
        return rc;
    }
    addr = nc_resolve(argv[go.index]);
    if (addr == INADDR_NONE) {
        fprintf(stderr, "nc: cannot find the address of %s\n", argv[go.index]);
        WSACleanup();
        return 1;
    }
    if (nc.zero) {
        if (nc.wait_s == 0)
            nc.wait_s = 2;
        rc = nc_scan(addr, argv[go.index], first, last);
        WSACleanup();
        return rc;
    }
    nc.s = socket(AF_INET, nc.udp ? SOCK_DGRAM : SOCK_STREAM, nc.udp ? IPPROTO_UDP : IPPROTO_TCP);
    if (nc.s == INVALID_SOCKET || !nc_bind(nc.s, (unsigned short)lport)) {
        fprintf(stderr, "nc: cannot make the socket (error %d)\n", WSAGetLastError());
        WSACleanup();
        return 1;
    }
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_port = htons((u_short)first);
    a.sin_addr.s_addr = addr;
    if (nc.udp) {
        nc.peer = a;
        nc.have_peer = TRUE;
        /* A connected UDP socket gets the replies of this peer only. */
        connect(nc.s, (struct sockaddr *)&a, sizeof a);
    } else if (!nc_connect(nc.s, &a)) {
        fprintf(stderr, "nc: connect to %s port %lu (tcp) failed\n", argv[go.index], first);
        closesocket(nc.s);
        WSACleanup();
        return 1;
    }
    nc_say(nc.udp ? "sending to" : "connected to", &a);
    if (!nc_relay())
        rc = 1;
    closesocket(nc.s);
    WSACleanup();
    return rc;
}
