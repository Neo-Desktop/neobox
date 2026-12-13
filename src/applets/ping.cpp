/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * ping.cpp - The "ping" applet. Measures ICMP and TCP latency.
 *
 * The functions are the same as those of PsPing.
 *
 * Usage: ping [-n count] [-w warmup] [-i interval] [-t] [-l size]
 *             destination[:port]
 *   -n  Number of measurements. The default is 4.
 *   -w  Number of warmup measurements. The default is 1.
 *   -i  Interval in seconds between measurements. The default is 1.
 *       0 sends the next request immediately.
 *   -t  Measure until CTRL+C.
 *   -l  ICMP data size in bytes. The default is 32.
 *
 * Without a port, the applet sends ICMP echo requests with
 * IcmpSendEcho (icmp.dll or iphlpapi.dll). With a port, it measures the
 * time of a TCP connect. Only IPv4 is supported, because Windows 9x
 * does not have IPv6.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>
#include <winsock.h>

#include "../applet.h"
#include "../lib/nbutil.h"

/* IP_OPTION_INFORMATION. */
struct ping_ipopt {
    UCHAR ttl;
    UCHAR tos;
    UCHAR flags;
    UCHAR options_size;
    UCHAR *options;
};

/* ICMP_ECHO_REPLY. */
struct ping_reply {
    ULONG address;
    ULONG status;
    ULONG rtt;
    USHORT data_size;
    USHORT reserved;
    PVOID data;
    struct ping_ipopt options;
};

typedef HANDLE(WINAPI *icmp_create_fn)(void);
typedef DWORD(WINAPI *icmp_send_fn)(HANDLE, ULONG, LPVOID, WORD, struct ping_ipopt *,
                                    LPVOID, DWORD, DWORD);
typedef BOOL(WINAPI *icmp_close_fn)(HANDLE);

/* Statistics of the measurements. */
struct ping_stats {
    unsigned long sent;
    unsigned long received;
    ULONGLONG min_us;
    ULONGLONG max_us;
    ULONGLONG sum_us;
};

static volatile BOOL ping_stop = FALSE;

/*
 * Console control handler. CTRL+C stops the measurement loop, and the
 * applet then writes the statistics.
 */
static BOOL WINAPI ping_ctrl(DWORD type)
{
    (void)type;
    ping_stop = TRUE;
    return TRUE;
}

/*
 * Returns the current performance counter value in microseconds.
 */
static ULONGLONG ping_us(void)
{
    static LARGE_INTEGER freq;
    LARGE_INTEGER now;

    if (freq.QuadPart == 0 && !QueryPerformanceFrequency(&freq))
        freq.QuadPart = 0;
    if (freq.QuadPart == 0)
        return (ULONGLONG)GetTickCount() * 1000ULL;
    QueryPerformanceCounter(&now);
    return (ULONGLONG)now.QuadPart * 1000000ULL / (ULONGLONG)freq.QuadPart;
}

/*
 * Writes a time in microseconds as milliseconds with two decimals, for
 * example "12.34ms", into buf. picolibc builds can lack float printf.
 */
static void ping_ms(ULONGLONG us, char *buf)
{
    sprintf(buf, "%lu.%02lums", (unsigned long)(us / 1000ULL),
            (unsigned long)((us % 1000ULL) / 10ULL));
}

/*
 * Adds one result to the statistics.
 */
static void ping_add(struct ping_stats *s, ULONGLONG us)
{
    if (s->received == 0 || us < s->min_us)
        s->min_us = us;
    if (us > s->max_us)
        s->max_us = us;
    s->sum_us += us;
    s->received++;
}

/*
 * Writes the statistics.
 */
static void ping_print_stats(const char *target, const struct ping_stats *s)
{
    char mn[32], mx[32], av[32];
    unsigned long lost = s->sent - s->received;

    printf("\nPing statistics for %s:\n", target);
    printf("  Sent = %lu, Received = %lu, Lost = %lu (%lu%% loss),\n", s->sent,
           s->received, lost, s->sent ? lost * 100UL / s->sent : 0UL);
    if (s->received > 0) {
        ping_ms(s->min_us, mn);
        ping_ms(s->max_us, mx);
        ping_ms(s->sum_us / s->received, av);
        printf("  Minimum = %s, Maximum = %s, Average = %s\n", mn, mx, av);
    }
}

/*
 * Finds the IPv4 address of a host name or a dotted address. Returns
 * INADDR_NONE if it cannot.
 */
static unsigned long ping_resolve(const char *host)
{
    unsigned long addr = inet_addr(host);
    struct hostent *he;

    if (addr != INADDR_NONE)
        return addr;
    he = gethostbyname(host);
    if (he == NULL || he->h_addrtype != AF_INET || he->h_addr_list[0] == NULL)
        return INADDR_NONE;
    memcpy(&addr, he->h_addr_list[0], sizeof addr);
    return addr;
}

/*
 * Measures one TCP connect to addr:port. Returns TRUE if the connect
 * was correct, with the time in *us and the local port in *lport. On
 * failure, *err gets the Winsock error code.
 */
static BOOL ping_tcp_once(unsigned long addr, unsigned short port, ULONGLONG *us,
                          unsigned short *lport, int *err)
{
    SOCKET s = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in sa;
    u_long nb = 1;
    fd_set wr, ex;
    struct timeval tv;
    ULONGLONG start;
    BOOL ok = FALSE;
    int n;

    *err = 0;
    if (s == INVALID_SOCKET) {
        *err = WSAGetLastError();
        return FALSE;
    }
    ioctlsocket(s, FIONBIO, &nb);
    memset(&sa, 0, sizeof sa);
    sa.sin_family = AF_INET;
    sa.sin_port = htons(port);
    sa.sin_addr.s_addr = addr;

    start = ping_us();
    if (connect(s, (struct sockaddr *)&sa, sizeof sa) == 0) {
        ok = TRUE;
    } else if (WSAGetLastError() == WSAEWOULDBLOCK) {
        FD_ZERO(&wr);
        FD_ZERO(&ex);
        FD_SET(s, &wr);
        FD_SET(s, &ex);
        tv.tv_sec = 4;
        tv.tv_usec = 0;
        n = select(0, NULL, &wr, &ex, &tv);
        ok = n > 0 && FD_ISSET(s, &wr) && !FD_ISSET(s, &ex);
        if (n == 0) {
            *err = WSAETIMEDOUT;
        } else if (!ok) {
            int len = sizeof *err;
            if (getsockopt(s, SOL_SOCKET, SO_ERROR, (char *)err, &len) != 0 || *err == 0)
                *err = WSAECONNREFUSED;
        }
    } else {
        *err = WSAGetLastError();
    }
    *us = ping_us() - start;
    if (ok) {
        struct sockaddr_in local;
        int len = sizeof local;
        *lport = 0;
        if (getsockname(s, (struct sockaddr *)&local, &len) == 0)
            *lport = ntohs(local.sin_port);
    }
    closesocket(s);
    return ok;
}

/*
 * Measures one ICMP echo. Returns TRUE if a reply came, with the time
 * in *us.
 */
static BOOL ping_icmp_once(HANDLE h, icmp_send_fn send, unsigned long addr, void *data,
                           WORD size, BYTE *reply, DWORD reply_size, ULONGLONG *us)
{
    ULONGLONG start = ping_us();
    DWORD n = send(h, addr, data, size, NULL, reply, reply_size, 4000);

    *us = ping_us() - start;
    return n > 0 && ((struct ping_reply *)reply)->status == 0;
}

/*
 * Entry function of the "ping" applet.
 */
int nb_applet_ping(int argc, char **argv)
{
    struct nb_getopt g;
    unsigned long count = 4, warmup = 1, interval = 1, size = 32, port = 0;
    BOOL forever = FALSE;
    char host[256];
    char *colon;
    unsigned long addr;
    struct in_addr ia;
    char target[300];
    struct ping_stats st;
    WSADATA wsa;
    HANDLE icmp = INVALID_HANDLE_VALUE;
    icmp_send_fn send = NULL;
    icmp_close_fn close_fn = NULL;
    BYTE *data = NULL, *reply = NULL;
    DWORD reply_size = 0;
    unsigned long i;
    int c;

    memset(&g, 0, sizeof g);
    while ((c = nb_getopt(argc, argv, "n:w:i:tl:4h?", &g)) != -1) {
        BOOL ok = TRUE;
        switch (c) {
        case 'n': ok = nb_parse_ulong(g.arg, &count); break;
        case 'w': ok = nb_parse_ulong(g.arg, &warmup); break;
        case 'i': ok = nb_parse_ulong(g.arg, &interval); break;
        case 'l': ok = nb_parse_ulong(g.arg, &size) && size <= 65500; break;
        case 't': forever = TRUE; break;
        case '4': break;
        default: ok = FALSE; break;
        }
        if (!ok) {
            fprintf(stderr, "Usage: ping [-n count] [-w warmup] [-i interval] [-t] "
                            "[-l size] destination[:port]\n");
            return c == 'h' ? 0 : 1;
        }
    }
    if (g.index >= argc) {
        fprintf(stderr, "Usage: ping [-n count] [-w warmup] [-i interval] [-t] "
                        "[-l size] destination[:port]\n");
        return 1;
    }
    lstrcpynA(host, argv[g.index], sizeof host);
    colon = strrchr(host, ':');
    if (colon != NULL) {
        *colon = '\0';
        if (!nb_parse_ulong(colon + 1, &port) || port == 0 || port > 65535) {
            fprintf(stderr, "ping: %s is not a correct port\n", colon + 1);
            return 1;
        }
    }

    if (WSAStartup(MAKEWORD(1, 1), &wsa) != 0) {
        fprintf(stderr, "ping: Winsock is not available\n");
        return 1;
    }
    addr = ping_resolve(host);
    if (addr == INADDR_NONE) {
        fprintf(stderr, "ping: cannot find the address of %s\n", host);
        WSACleanup();
        return 1;
    }
    ia.s_addr = addr;

    if (port == 0) {
        icmp_create_fn create =
            (icmp_create_fn)(void *)nb_proc("iphlpapi.dll", "IcmpCreateFile");
        const char *dll = "iphlpapi.dll";
        if (create == NULL) {
            dll = "icmp.dll";
            create = (icmp_create_fn)(void *)nb_proc(dll, "IcmpCreateFile");
        }
        send = (icmp_send_fn)(void *)nb_proc(dll, "IcmpSendEcho");
        close_fn = (icmp_close_fn)(void *)nb_proc(dll, "IcmpCloseHandle");
        if (create == NULL || send == NULL || close_fn == NULL ||
            (icmp = create()) == INVALID_HANDLE_VALUE) {
            fprintf(stderr, "ping: ICMP is not available on this Windows\n");
            WSACleanup();
            return 1;
        }
        reply_size = (DWORD)(sizeof(struct ping_reply) + size + 64);
        data = (BYTE *)nb_alloc(size);
        reply = (BYTE *)nb_alloc(reply_size);
        if (data == NULL || reply == NULL) {
            close_fn(icmp);
            WSACleanup();
            return 1;
        }
        for (i = 0; i < size; i++)
            data[i] = (BYTE)('a' + i % 23);
        sprintf(target, "%s", inet_ntoa(ia));
        printf("Pinging %s with %lu bytes of data:\n", target, size);
    } else {
        sprintf(target, "%s:%lu", inet_ntoa(ia), port);
        printf("TCP connect to %s:\n", target);
    }
    if (forever)
        printf("Infinite iterations (warmup %lu) ping test:\n", warmup);
    else
        printf("%lu iterations (warmup %lu) ping test:\n", count + warmup, warmup);

    SetConsoleCtrlHandler(ping_ctrl, TRUE);
    memset(&st, 0, sizeof st);
    for (i = 0; !ping_stop && (forever || i < count + warmup); i++) {
        BOOL is_warmup = i < warmup;
        ULONGLONG us = 0;
        char ms[32];
        BOOL ok;

        if (port == 0) {
            ok = ping_icmp_once(icmp, send, addr, data, (WORD)size, reply, reply_size, &us);
            ping_ms(us, ms);
            if (ok)
                printf("Reply from %s:%s %s\n", target, is_warmup ? " (warmup)" : "", ms);
            else
                printf("Request to %s%s timed out.\n", target, is_warmup ? " (warmup)" : "");
        } else {
            unsigned short lport = 0;
            int err = 0;
            ok = ping_tcp_once(addr, (unsigned short)port, &us, &lport, &err);
            ping_ms(us, ms);
            if (ok)
                printf("Connecting to %s%s: from port %u: %s\n", target,
                       is_warmup ? " (warmup)" : "", (unsigned)lport, ms);
            else
                printf("Connecting to %s%s: failed (error %d).\n", target,
                       is_warmup ? " (warmup)" : "", err);
        }
        if (!is_warmup) {
            st.sent++;
            if (ok)
                ping_add(&st, us);
        }
        if (interval > 0 && !ping_stop && (forever || i + 1 < count + warmup)) {
            DWORD left = interval * 1000UL;
            /* Sleep in small steps so that CTRL+C stops the applet fast. */
            while (left > 0 && !ping_stop) {
                DWORD step = left > 100 ? 100 : left;
                Sleep(step);
                left -= step;
            }
        }
    }
    SetConsoleCtrlHandler(ping_ctrl, FALSE);
    ping_print_stats(target, &st);

    if (icmp != INVALID_HANDLE_VALUE)
        close_fn(icmp);
    nb_free(data);
    nb_free(reply);
    WSACleanup();
    return st.received > 0 ? 0 : 1;
}
