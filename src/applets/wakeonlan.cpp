/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * wakeonlan.cpp - The "wakeonlan" applet. Sends a Wake-on-LAN "magic
 * packet" to one or more computers.
 *
 * The functions are the same as those of WakeMeOnLan (command line part).
 *
 * Usage: wakeonlan [-b address] [-p port] [-n count] mac [mac ...]
 *   -b  Send to this IPv4 address. The default is 255.255.255.255.
 *       Use the broadcast address of a subnet, for example 192.168.1.255.
 *   -p  Send to this UDP port. The default is 9.
 *   -n  Send each packet this number of times. The default is 1.
 *
 * A MAC address has 12 hexadecimal digits. The applet accepts ":", "-"
 * and "." between the digits, for example 00-11-22-33-44-55.
 *
 * The packet has 6 bytes of 0xFF and then 16 copies of the MAC address.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>
#include <winsock.h>

#include "../applet.h"
#include "../lib/nbutil.h"

#define WOL_PACKET_SIZE 102

/*
 * Converts the text of a MAC address into 6 bytes. Returns TRUE if the
 * text has exactly 12 hexadecimal digits and only ":", "-" or "."
 * between them.
 */
static BOOL wol_parse_mac(const char *text, BYTE *mac)
{
    int digits = 0;
    const char *p;

    memset(mac, 0, 6);
    for (p = text; *p; p++) {
        int v;

        if (*p >= '0' && *p <= '9')
            v = *p - '0';
        else if (*p >= 'a' && *p <= 'f')
            v = *p - 'a' + 10;
        else if (*p >= 'A' && *p <= 'F')
            v = *p - 'A' + 10;
        else if (*p == ':' || *p == '-' || *p == '.')
            continue;
        else
            return FALSE;
        if (digits >= 12)
            return FALSE;
        mac[digits / 2] = (BYTE)((mac[digits / 2] << 4) | v);
        digits++;
    }
    return digits == 12;
}

/*
 * Fills packet with the magic packet for the MAC address mac.
 */
static void wol_make_packet(const BYTE *mac, BYTE *packet)
{
    int i;

    memset(packet, 0xFF, 6);
    for (i = 0; i < 16; i++)
        memcpy(packet + 6 + i * 6, mac, 6);
}

/*
 * Writes the usage text to standard error and returns 2.
 */
static int wol_usage(void)
{
    fprintf(stderr, "Usage: wakeonlan [-b address] [-p port] [-n count] mac [mac ...]\n"
                    "  -b  Send to this IPv4 address (default 255.255.255.255).\n"
                    "  -p  Send to this UDP port (default 9).\n"
                    "  -n  Send each packet this number of times (default 1).\n");
    return 2;
}

/*
 * Entry function of the "wakeonlan" applet.
 */
int nb_applet_wakeonlan(int argc, char **argv)
{
    struct nb_getopt go;
    const char *target = "255.255.255.255";
    unsigned long port = 9, count = 1, n;
    struct sockaddr_in to;
    WSADATA wsa;
    SOCKET s;
    BOOL bad = FALSE, on = TRUE;
    int c, i, failed = 0;

    memset(&go, 0, sizeof go);
    while ((c = nb_getopt(argc, argv, "b:p:n:", &go)) != -1) {
        if (c == 'b')
            target = go.arg;
        else if (c == 'p' && nb_parse_ulong(go.arg, &n) && n > 0 && n < 65536)
            port = n;
        else if (c == 'n' && nb_parse_ulong(go.arg, &n) && n > 0 && n <= 100)
            count = n;
        else
            bad = TRUE;
    }
    if (bad || go.index >= argc)
        return wol_usage();
    for (i = go.index; i < argc; i++) {
        BYTE mac[6];
        if (!wol_parse_mac(argv[i], mac)) {
            fprintf(stderr, "wakeonlan: %s is not a MAC address\n", argv[i]);
            return 2;
        }
    }

    if (WSAStartup(MAKEWORD(1, 1), &wsa) != 0) {
        fprintf(stderr, "wakeonlan: cannot start Windows Sockets\n");
        return 1;
    }
    memset(&to, 0, sizeof to);
    to.sin_family = AF_INET;
    to.sin_port = htons((u_short)port);
    to.sin_addr.s_addr = inet_addr(target);
    if (to.sin_addr.s_addr == INADDR_NONE && strcmp(target, "255.255.255.255") != 0) {
        struct hostent *he = gethostbyname(target);
        if (he == NULL || he->h_length != 4) {
            fprintf(stderr, "wakeonlan: cannot find the address of %s\n", target);
            WSACleanup();
            return 1;
        }
        memcpy(&to.sin_addr, he->h_addr_list[0], 4);
    }
    s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s == INVALID_SOCKET) {
        fprintf(stderr, "wakeonlan: cannot make a socket (error %d)\n", WSAGetLastError());
        WSACleanup();
        return 1;
    }
    setsockopt(s, SOL_SOCKET, SO_BROADCAST, (const char *)&on, sizeof on);

    for (i = go.index; i < argc; i++) {
        BYTE mac[6], packet[WOL_PACKET_SIZE];
        unsigned long k;
        BOOL ok = TRUE;

        wol_parse_mac(argv[i], mac);
        wol_make_packet(mac, packet);
        for (k = 0; k < count; k++) {
            if (sendto(s, (const char *)packet, WOL_PACKET_SIZE, 0, (struct sockaddr *)&to,
                       sizeof to) != WOL_PACKET_SIZE)
                ok = FALSE;
        }
        if (ok) {
            printf("Sent a magic packet to %02X-%02X-%02X-%02X-%02X-%02X through %s:%lu\n",
                   mac[0], mac[1], mac[2], mac[3], mac[4], mac[5], inet_ntoa(to.sin_addr), port);
        } else {
            fprintf(stderr, "wakeonlan: cannot send to %s (error %d)\n", argv[i],
                    WSAGetLastError());
            failed++;
        }
    }
    closesocket(s);
    WSACleanup();
    return failed ? 1 : 0;
}
