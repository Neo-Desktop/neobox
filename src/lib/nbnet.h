/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * nbnet.h - Reads the TCP and UDP connection tables of Windows, with
 * the owner process where Windows gives it. IPHLPAPI.DLL loads at run
 * time.
 */
#ifndef NB_NET_H
#define NB_NET_H

#include <windows.h>

#define NB_CONN_NO_PID ((DWORD)-1)
#define NB_CONN_LISTEN 2

/* One row of a connection table. */
struct nb_conn {
    BOOL tcp;              /* TRUE for TCP, FALSE for UDP. */
    BOOL v6;               /* TRUE for IPv6. */
    BYTE laddr[16];        /* Local address (4 or 16 bytes). */
    BYTE raddr[16];        /* Remote address. */
    WORD lport;            /* Local port in host byte order. */
    WORD rport;            /* Remote port in host byte order. */
    DWORD state;           /* TCP state (MIB_TCP_STATE). */
    DWORD pid;             /* Owner, or NB_CONN_NO_PID. */
};

/* A growing list of rows. */
struct nb_connlist {
    struct nb_conn *rows;   /* The rows. */
    DWORD count;           /* Number of rows. */
    DWORD cap;             /* Number of rows that rows can hold. */
};

/*
 * Adds the rows of the TCP table (tcp TRUE) and of the UDP table (udp
 * TRUE), IPv4 and IPv6, to *l. Set *l to zero before the first call.
 * Returns NO_ERROR, ERROR_MOD_NOT_FOUND if this Windows has no
 * IPHLPAPI.DLL, or the error of a table that the function cannot read.
 * The tables of Windows 98, ME, NT 4.0 SP4, 2000 and XP before SP2
 * give no process IDs.
 */
DWORD nb_conn_table(struct nb_connlist *l, BOOL tcp, BOOL udp);

/*
 * Releases the rows of *l.
 */
void nb_conn_free(struct nb_connlist *l);

/*
 * Writes an address and a port as "a.b.c.d:port" or "[v6]:port" into
 * out. out must have space for 64 characters.
 */
void nb_conn_addr(const BYTE *a, BOOL v6, WORD port, char *out);

/*
 * Returns the name of a TCP state, for example "ESTABLISHED".
 */
const char *nb_conn_state(DWORD s);

#endif
