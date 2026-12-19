/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * nbnet.cpp - Reads the TCP and UDP connection tables of Windows.
 */
#include "nbnet.h"

#include <stdio.h>
#include <string.h>

#include "nbutil.h"

#define NB_CN_AF_INET 2
#define NB_CN_AF_INET6 23
#define NB_CN_TCP_OWNER_PID_ALL 5
#define NB_CN_UDP_OWNER_PID 1

typedef DWORD(WINAPI *cn_ext_fn)(PVOID, PDWORD, BOOL, ULONG, int, ULONG);
typedef DWORD(WINAPI *cn_table_fn)(PVOID, PDWORD, BOOL);
typedef DWORD(WINAPI *cn_stack_fn)(PVOID *, BOOL, HANDLE, DWORD, DWORD);

/*
 * Adds an empty row to the list and returns it, or NULL if there is
 * not sufficient memory.
 */
static struct nb_conn *cn_add(struct nb_connlist *l)
{
    if (l->count == l->cap) {
        DWORD cap = l->cap ? l->cap * 2 : 64;
        void *p = nb_realloc(l->rows, cap * sizeof *l->rows);
        if (p == NULL)
            return NULL;
        l->rows = (struct nb_conn *)p;
        l->cap = cap;
    }
    memset(&l->rows[l->count], 0, sizeof *l->rows);
    return &l->rows[l->count++];
}

/*
 * Returns the port number of a table DWORD (network byte order in the
 * low 16 bits) in host byte order.
 */
static WORD cn_port(DWORD v)
{
    return (WORD)(((v & 0xff) << 8) | ((v >> 8) & 0xff));
}

/*
 * Calls a table function that takes (buffer, size, ...) until the
 * buffer is sufficiently large. Returns the buffer or NULL. The caller
 * releases it with nb_free().
 */
static BYTE *cn_get(cn_ext_fn ext, cn_table_fn plain, ULONG af, int cls)
{
    DWORD size = 0, rc;
    BYTE *buf = NULL;
    int tries;

    for (tries = 0; tries < 5; tries++) {
        if (ext != NULL)
            rc = ext(buf, &size, TRUE, af, cls, 0);
        else
            rc = plain(buf, &size, TRUE);
        if (rc == NO_ERROR && buf != NULL)
            return buf;
        if (rc != ERROR_INSUFFICIENT_BUFFER && rc != NO_ERROR)
            break;
        nb_free(buf);
        size += 4096;
        buf = (BYTE *)nb_alloc(size);
        if (buf == NULL)
            return NULL;
    }
    nb_free(buf);
    return NULL;
}

/*
 * Adds the rows of the IPv4 TCP table. Returns FALSE if the applet
 * cannot read the table.
 */
static BOOL cn_tcp4(struct nb_connlist *l, HMODULE ip)
{
    cn_ext_fn ext = (cn_ext_fn)(void *)GetProcAddress(ip, "GetExtendedTcpTable");
    cn_stack_fn stack =
        (cn_stack_fn)(void *)GetProcAddress(ip, "AllocateAndGetTcpExTableFromStack");
    cn_table_fn plain = (cn_table_fn)(void *)GetProcAddress(ip, "GetTcpTable");
    BYTE *buf = NULL;
    DWORD n, i, stride = 24;
    BOOL heap = FALSE;

    if (ext != NULL) {
        buf = cn_get(ext, NULL, NB_CN_AF_INET, NB_CN_TCP_OWNER_PID_ALL);
    } else if (stack != NULL) {
        if (stack((PVOID *)&buf, TRUE, GetProcessHeap(), 0, NB_CN_AF_INET) != NO_ERROR)
            buf = NULL;
        heap = TRUE;
    } else if (plain != NULL) {
        buf = cn_get(NULL, plain, 0, 0);
        stride = 20;
    }
    if (buf == NULL)
        return FALSE;
    /* Rows: state, local addr, local port, remote addr, remote port, [pid]. */
    memcpy(&n, buf, 4);
    for (i = 0; i < n; i++) {
        const BYTE *p = buf + 4 + i * stride;
        DWORD v[6];
        struct nb_conn *r = cn_add(l);
        if (r == NULL)
            break;
        memcpy(v, p, stride);
        r->tcp = TRUE;
        r->state = v[0];
        memcpy(r->laddr, &v[1], 4);
        r->lport = cn_port(v[2]);
        memcpy(r->raddr, &v[3], 4);
        r->rport = r->state == NB_CONN_LISTEN ? 0 : cn_port(v[4]);
        r->pid = stride == 24 ? v[5] : NB_CONN_NO_PID;
    }
    if (heap)
        HeapFree(GetProcessHeap(), 0, buf);
    else
        nb_free(buf);
    return TRUE;
}

/*
 * Adds the rows of the IPv4 UDP table. Returns FALSE if the applet
 * cannot read the table.
 */
static BOOL cn_udp4(struct nb_connlist *l, HMODULE ip)
{
    cn_ext_fn ext = (cn_ext_fn)(void *)GetProcAddress(ip, "GetExtendedUdpTable");
    cn_stack_fn stack =
        (cn_stack_fn)(void *)GetProcAddress(ip, "AllocateAndGetUdpExTableFromStack");
    cn_table_fn plain = (cn_table_fn)(void *)GetProcAddress(ip, "GetUdpTable");
    BYTE *buf = NULL;
    DWORD n, i, stride = 12;
    BOOL heap = FALSE;

    if (ext != NULL) {
        buf = cn_get(ext, NULL, NB_CN_AF_INET, NB_CN_UDP_OWNER_PID);
    } else if (stack != NULL) {
        if (stack((PVOID *)&buf, TRUE, GetProcessHeap(), 0, NB_CN_AF_INET) != NO_ERROR)
            buf = NULL;
        heap = TRUE;
    } else if (plain != NULL) {
        buf = cn_get(NULL, plain, 0, 0);
        stride = 8;
    }
    if (buf == NULL)
        return FALSE;
    /* Rows: local addr, local port, [pid]. */
    memcpy(&n, buf, 4);
    for (i = 0; i < n; i++) {
        DWORD v[3];
        struct nb_conn *r = cn_add(l);
        if (r == NULL)
            break;
        memcpy(v, buf + 4 + i * stride, stride);
        memcpy(r->laddr, &v[0], 4);
        r->lport = cn_port(v[1]);
        r->pid = stride == 12 ? v[2] : NB_CONN_NO_PID;
    }
    if (heap)
        HeapFree(GetProcessHeap(), 0, buf);
    else
        nb_free(buf);
    return TRUE;
}

/*
 * Adds the rows of the IPv6 TCP and UDP tables (Windows Vista and
 * later).
 */
static void cn_v6(struct nb_connlist *l, HMODULE ip, BOOL want_tcp, BOOL want_udp)
{
    cn_ext_fn tcp = (cn_ext_fn)(void *)GetProcAddress(ip, "GetExtendedTcpTable");
    cn_ext_fn udp = (cn_ext_fn)(void *)GetProcAddress(ip, "GetExtendedUdpTable");
    BYTE *buf;
    DWORD n, i;

    /* TCP row: laddr[16], scope, lport, raddr[16], scope, rport, state, pid. */
    if (want_tcp && tcp != NULL &&
        (buf = cn_get(tcp, NULL, NB_CN_AF_INET6, NB_CN_TCP_OWNER_PID_ALL)) != NULL) {
        memcpy(&n, buf, 4);
        for (i = 0; i < n; i++) {
            const BYTE *p = buf + 4 + i * 56;
            DWORD v;
            struct nb_conn *r = cn_add(l);
            if (r == NULL)
                break;
            r->tcp = r->v6 = TRUE;
            memcpy(r->laddr, p, 16);
            memcpy(&v, p + 20, 4);
            r->lport = cn_port(v);
            memcpy(r->raddr, p + 24, 16);
            memcpy(&r->state, p + 48, 4);
            memcpy(&v, p + 44, 4);
            r->rport = r->state == NB_CONN_LISTEN ? 0 : cn_port(v);
            memcpy(&r->pid, p + 52, 4);
        }
        nb_free(buf);
    }
    /* UDP row: laddr[16], scope, lport, pid. */
    if (want_udp && udp != NULL &&
        (buf = cn_get(udp, NULL, NB_CN_AF_INET6, NB_CN_UDP_OWNER_PID)) != NULL) {
        memcpy(&n, buf, 4);
        for (i = 0; i < n; i++) {
            const BYTE *p = buf + 4 + i * 28;
            DWORD v;
            struct nb_conn *r = cn_add(l);
            if (r == NULL)
                break;
            r->v6 = TRUE;
            memcpy(r->laddr, p, 16);
            memcpy(&v, p + 20, 4);
            r->lport = cn_port(v);
            memcpy(&r->pid, p + 24, 4);
        }
        nb_free(buf);
    }
}

/*
 * Writes an address and a port as "a.b.c.d:port" or "[v6]:port" into
 * out. out must have space for 64 characters.
 */
void nb_conn_addr(const BYTE *a, BOOL v6, WORD port, char *out)
{
    WORD g[8];
    int i, best = -1, best_len = 0, run = -1, run_len = 0;
    char *p = out;

    if (!v6) {
        sprintf(out, "%u.%u.%u.%u:%u", a[0], a[1], a[2], a[3], (unsigned)port);
        return;
    }
    for (i = 0; i < 8; i++)
        g[i] = (WORD)((a[i * 2] << 8) | a[i * 2 + 1]);
    /* Find the longest run of zero groups for "::" (RFC 5952). */
    for (i = 0; i <= 8; i++) {
        if (i < 8 && g[i] == 0) {
            if (run < 0) {
                run = i;
                run_len = 0;
            }
            run_len++;
        } else if (run >= 0) {
            if (run_len > best_len && run_len > 1) {
                best = run;
                best_len = run_len;
            }
            run = -1;
        }
    }
    *p++ = '[';
    for (i = 0; i < 8; i++) {
        if (i == best) {
            *p++ = ':';
            *p++ = ':';
            i += best_len - 1;
            continue;
        }
        if (i > 0 && i != best + best_len)
            *p++ = ':';
        p += sprintf(p, "%x", (unsigned)g[i]);
    }
    sprintf(p, "]:%u", (unsigned)port);
}

/*
 * Returns the name of a TCP state.
 */
const char *nb_conn_state(DWORD s)
{
    static const char *const names[] = {"",           "CLOSED",     "LISTENING",
                                        "SYN_SENT",   "SYN_RCVD",   "ESTABLISHED",
                                        "FIN_WAIT1",  "FIN_WAIT2",  "CLOSE_WAIT",
                                        "CLOSING",    "LAST_ACK",   "TIME_WAIT",
                                        "DELETE_TCB"};
    return s < sizeof names / sizeof names[0] ? names[s] : "UNKNOWN";
}

/*
 * Adds the rows of the TCP and UDP tables to *l.
 */
DWORD nb_conn_table(struct nb_connlist *l, BOOL tcp, BOOL udp)
{
    HMODULE ip = LoadLibraryA("iphlpapi.dll");
    DWORD err = NO_ERROR;

    if (ip == NULL)
        return ERROR_MOD_NOT_FOUND;
    if (tcp && !cn_tcp4(l, ip))
        err = GetLastError() != NO_ERROR ? GetLastError() : ERROR_NOT_SUPPORTED;
    if (udp && !cn_udp4(l, ip) && err == NO_ERROR)
        err = GetLastError() != NO_ERROR ? GetLastError() : ERROR_NOT_SUPPORTED;
    cn_v6(l, ip, tcp, udp);
    return err;
}

/*
 * Releases the rows of *l.
 */
void nb_conn_free(struct nb_connlist *l)
{
    nb_free(l->rows);
    memset(l, 0, sizeof *l);
}
