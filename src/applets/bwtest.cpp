/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * bwtest.cpp - The "bwtest" applet. Measures the TCP bandwidth between
 * two computers that both run neobox.
 *
 * The functions are the same as those of the bandwidth test of PsPing
 * (-b).
 *
 * Usage: bwtest -s [-p port] [-1]
 *        bwtest [-n size] [-l buffer] [-r] [-p port] host
 *   -s  Server: wait for tests. The default port is 7777.
 *   -1  With -s: stop after one test.
 *   -n  Send this number of bytes (suffix K, M or G). The default is 100M.
 *   -l  The size of each send, in bytes (suffix K or M). The default is 64K.
 *   -r  Receive from the server, not send to it.
 *   -p  The TCP port.
 *
 * Each test starts with a 12-byte request: the text "NBBW", the
 * direction (0: to the server, 1: from the server) and the byte count.
 * The receiver answers with the 8-byte count that it received.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>
#include <winsock.h>

#include "../applet.h"
#include "../lib/nbutil.h"

#define BW_PORT 7777
#define BW_MAX_BUFFER (4UL * 1024UL * 1024UL)

/* The request that starts a test. */
struct bw_request {
    char magic[4];
    DWORD direction;
    DWORD bytes_lo, bytes_hi;
};

/*
 * Reads a size with an optional suffix K, M or G into *out. Returns
 * FALSE if the text is not a size.
 */
static BOOL bw_size(const char *text, ULONGLONG *out)
{
    char *end;
    ULONGLONG v = (ULONGLONG)strtoul(text, &end, 10);

    if (end == text)
        return FALSE;
    switch (*end) {
    case 'k': case 'K': v <<= 10; end++; break;
    case 'm': case 'M': v <<= 20; end++; break;
    case 'g': case 'G': v <<= 30; end++; break;
    }
    *out = v;
    return *end == '\0' && v > 0;
}

/*
 * Sends all len bytes. Returns FALSE on an error.
 */
static BOOL bw_send_all(SOCKET s, const char *buf, int len)
{
    while (len > 0) {
        int n = send(s, buf, len, 0);
        if (n <= 0)
            return FALSE;
        buf += n;
        len -= n;
    }
    return TRUE;
}

/*
 * Receives exactly len bytes. Returns FALSE if the connection closes
 * first.
 */
static BOOL bw_recv_all(SOCKET s, char *buf, int len)
{
    while (len > 0) {
        int n = recv(s, buf, len, 0);
        if (n <= 0)
            return FALSE;
        buf += n;
        len -= n;
    }
    return TRUE;
}

/*
 * Sends "bytes" bytes from buf (size bytes each time). Returns FALSE on
 * an error.
 */
static BOOL bw_pump_out(SOCKET s, char *buf, DWORD size, ULONGLONG bytes)
{
    while (bytes > 0) {
        int n = (int)(bytes < size ? bytes : size);
        if (!bw_send_all(s, buf, n))
            return FALSE;
        bytes -= (ULONGLONG)n;
    }
    return TRUE;
}

/*
 * Receives until "bytes" bytes arrived or the connection closes.
 * Returns the number of bytes received.
 */
static ULONGLONG bw_pump_in(SOCKET s, char *buf, DWORD size, ULONGLONG bytes)
{
    ULONGLONG got = 0;

    while (got < bytes) {
        int want = (int)(bytes - got < size ? bytes - got : size);
        int n = recv(s, buf, want, 0);
        if (n <= 0)
            break;
        got += (ULONGLONG)n;
    }
    return got;
}

/*
 * Writes the result line: bytes, seconds and speed.
 */
static void bw_report(const char *what, ULONGLONG bytes, DWORD ms)
{
    double secs = ms > 0 ? ms / 1000.0 : 0.001;
    char num[32];

    nb_format_u64(bytes, num, TRUE);
    printf("%s %s bytes in %.2f s: %.2f MB/s (%.1f Mbit/s)\n", what, num, secs,
           (double)bytes / secs / 1048576.0, (double)bytes * 8.0 / secs / 1000000.0);
    fflush(stdout);
}

/*
 * Serves one test on the connection c.
 */
static void bw_serve_one(SOCKET c, char *buf, DWORD size)
{
    struct bw_request rq;
    ULONGLONG bytes, got;
    DWORD start;

    if (!bw_recv_all(c, (char *)&rq, sizeof rq) || memcmp(rq.magic, "NBBW", 4) != 0)
        return;
    bytes = ((ULONGLONG)rq.bytes_hi << 32) | rq.bytes_lo;
    start = GetTickCount();
    if (rq.direction == 0) {
        got = bw_pump_in(c, buf, size, bytes);
        bw_send_all(c, (const char *)&got, sizeof got);
        bw_report("Received", got, GetTickCount() - start);
    } else {
        bw_pump_out(c, buf, size, bytes);
        bw_report("Sent", bytes, GetTickCount() - start);
    }
}

/*
 * Runs the server. Returns the exit code.
 */
static int bw_server(WORD port, BOOL once, char *buf, DWORD size)
{
    struct sockaddr_in a;
    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);

    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_port = htons(port);
    if (s == INVALID_SOCKET || bind(s, (struct sockaddr *)&a, sizeof a) != 0 || listen(s, 4) != 0) {
        nb_win_error("bwtest", "cannot listen on the port", (DWORD)WSAGetLastError());
        if (s != INVALID_SOCKET)
            closesocket(s);
        return 1;
    }
    printf("bwtest: waiting for tests on port %u\n", (unsigned)port);
    fflush(stdout);
    do {
        SOCKET c = accept(s, NULL, NULL);
        if (c == INVALID_SOCKET)
            break;
        bw_serve_one(c, buf, size);
        closesocket(c);
    } while (!once);
    closesocket(s);
    return 0;
}

/*
 * Runs a test against the server host. Returns the exit code.
 */
static int bw_client(const char *host, WORD port, BOOL receive, ULONGLONG bytes, char *buf,
                     DWORD size)
{
    struct sockaddr_in a;
    struct bw_request rq;
    ULONGLONG got = 0;
    SOCKET s;
    DWORD start;

    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_port = htons(port);
    a.sin_addr.s_addr = inet_addr(host);
    if (a.sin_addr.s_addr == INADDR_NONE) {
        struct hostent *he = gethostbyname(host);
        if (he == NULL) {
            fprintf(stderr, "bwtest: cannot find the host %s\n", host);
            return 1;
        }
        memcpy(&a.sin_addr, he->h_addr_list[0], 4);
    }
    s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET || connect(s, (struct sockaddr *)&a, sizeof a) != 0) {
        nb_win_error("bwtest", "cannot connect to the server", (DWORD)WSAGetLastError());
        if (s != INVALID_SOCKET)
            closesocket(s);
        return 1;
    }
    memcpy(rq.magic, "NBBW", 4);
    rq.direction = receive ? 1 : 0;
    rq.bytes_lo = (DWORD)bytes;
    rq.bytes_hi = (DWORD)(bytes >> 32);
    start = GetTickCount();
    if (!bw_send_all(s, (const char *)&rq, sizeof rq)) {
        closesocket(s);
        return 1;
    }
    if (receive) {
        got = bw_pump_in(s, buf, size, bytes);
        bw_report("Received", got, GetTickCount() - start);
    } else {
        if (!bw_pump_out(s, buf, size, bytes) || !bw_recv_all(s, (char *)&got, sizeof got)) {
            fprintf(stderr, "bwtest: the connection closed during the test\n");
            closesocket(s);
            return 1;
        }
        bw_report("Sent", got, GetTickCount() - start);
    }
    closesocket(s);
    return got == bytes ? 0 : 1;
}

/*
 * Entry function of the "bwtest" applet.
 */
int nb_applet_bwtest(int argc, char **argv)
{
    ULONGLONG bytes = 100ULL << 20, buffer = 64ULL << 10;
    unsigned long port = BW_PORT;
    BOOL server = FALSE, once = FALSE, receive = FALSE;
    struct nb_getopt go;
    WSADATA wsa;
    char *buf;
    int c, rc;

    memset(&go, 0, sizeof go);
    while ((c = nb_getopt(argc, argv, "s1n:l:rp:", &go)) != -1) {
        BOOL ok = TRUE;
        if (c == 's')
            server = TRUE;
        else if (c == '1')
            once = TRUE;
        else if (c == 'r')
            receive = TRUE;
        else if (c == 'n')
            ok = bw_size(go.arg, &bytes);
        else if (c == 'l')
            ok = bw_size(go.arg, &buffer) && buffer <= BW_MAX_BUFFER;
        else if (c == 'p')
            ok = nb_parse_ulong(go.arg, &port) && port >= 1 && port <= 65535;
        else
            ok = FALSE;
        if (!ok) {
            fprintf(stderr, "Usage: bwtest -s [-p port] [-1]\n"
                            "       bwtest [-n size] [-l buffer] [-r] [-p port] host\n");
            return 2;
        }
    }
    if (server ? go.index != argc : go.index + 1 != argc) {
        fprintf(stderr, "Usage: bwtest -s [-p port] [-1]\n"
                        "       bwtest [-n size] [-l buffer] [-r] [-p port] host\n");
        return 2;
    }
    if (WSAStartup(MAKEWORD(1, 1), &wsa) != 0) {
        fprintf(stderr, "bwtest: cannot start Windows Sockets\n");
        return 1;
    }
    buf = (char *)VirtualAlloc(NULL, (SIZE_T)buffer, MEM_COMMIT, PAGE_READWRITE);
    if (buf == NULL) {
        WSACleanup();
        fprintf(stderr, "bwtest: not sufficient memory\n");
        return 1;
    }
    if (server)
        rc = bw_server((WORD)port, once, buf, (DWORD)buffer);
    else
        rc = bw_client(argv[go.index], (WORD)port, receive, bytes, buf, (DWORD)buffer);
    VirtualFree(buf, 0, MEM_RELEASE);
    WSACleanup();
    return rc;
}
