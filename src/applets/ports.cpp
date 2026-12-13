/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * ports.cpp - The "ports" applet. Shows the open TCP and UDP ports and
 * the processes that own them.
 *
 * The functions are the same as those of the console versions of
 * TCPView and CurrPorts.
 *
 * Usage: ports [-t] [-u] [-l] [-c] [name | pid]
 *   -t  Show only TCP.
 *   -u  Show only UDP.
 *   -l  Show only listening TCP ports, and UDP ports.
 *   -c  Write CSV.
 *   name | pid  Show only the ports of these processes.
 *
 * The tables come from iphlpapi.dll. GetExtendedTcpTable (Windows XP
 * SP2 and later) gives the process IDs and IPv6. On Windows XP before
 * SP2, AllocateAndGetTcpExTableFromStack gives the process IDs. On
 * Windows 98, ME, NT 4.0 SP4 and 2000, GetTcpTable gives no process
 * IDs. Windows 95 does not have iphlpapi.dll.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbproc.h"
#include "../lib/nbutil.h"

#define PT_AF_INET 2
#define PT_AF_INET6 23
#define PT_TCP_OWNER_PID_ALL 5
#define PT_UDP_OWNER_PID 1
#define PT_LISTEN 2
#define PT_NO_PID ((DWORD)-1)

/* One row of the result. */
struct pt_row {
    BOOL tcp;              /* TRUE for TCP, FALSE for UDP. */
    BOOL v6;               /* TRUE for IPv6. */
    BYTE laddr[16];        /* Local address (4 or 16 bytes). */
    BYTE raddr[16];        /* Remote address. */
    WORD lport;            /* Local port in host byte order. */
    WORD rport;            /* Remote port in host byte order. */
    DWORD state;           /* TCP state (MIB_TCP_STATE). */
    DWORD pid;             /* Owner, or PT_NO_PID. */
};

/* A growing list of rows. */
struct pt_list {
    struct pt_row *rows;   /* The rows. */
    DWORD count;           /* Number of rows. */
    DWORD cap;             /* Number of rows that rows can hold. */
};

/* Options of the applet. */
struct pt_opts {
    BOOL tcp;              /* Show TCP. */
    BOOL udp;              /* Show UDP. */
    BOOL listen;           /* Show only listening TCP ports. */
    BOOL csv;              /* Write CSV. */
};

typedef DWORD(WINAPI *pt_ext_fn)(PVOID, PDWORD, BOOL, ULONG, int, ULONG);
typedef DWORD(WINAPI *pt_table_fn)(PVOID, PDWORD, BOOL);
typedef DWORD(WINAPI *pt_stack_fn)(PVOID *, BOOL, HANDLE, DWORD, DWORD);

/*
 * Writes the usage text to standard error.
 */
static void pt_usage(void)
{
    fprintf(stderr, "Usage: ports [-t] [-u] [-l] [-c] [name | pid]\n"
                    "  -t  Show only TCP.\n"
                    "  -u  Show only UDP.\n"
                    "  -l  Show only listening TCP ports, and UDP ports.\n"
                    "  -c  Write CSV.\n");
}

/*
 * Adds an empty row to the list and returns it, or NULL if there is
 * not sufficient memory.
 */
static struct pt_row *pt_add(struct pt_list *l)
{
    if (l->count == l->cap) {
        DWORD cap = l->cap ? l->cap * 2 : 64;
        void *p = nb_realloc(l->rows, cap * sizeof *l->rows);
        if (p == NULL)
            return NULL;
        l->rows = (struct pt_row *)p;
        l->cap = cap;
    }
    memset(&l->rows[l->count], 0, sizeof *l->rows);
    return &l->rows[l->count++];
}

/*
 * Returns the port number of a table DWORD (network byte order in the
 * low 16 bits) in host byte order.
 */
static WORD pt_port(DWORD v)
{
    return (WORD)(((v & 0xff) << 8) | ((v >> 8) & 0xff));
}

/*
 * Calls a table function that takes (buffer, size, ...) until the
 * buffer is sufficiently large. Returns the buffer or NULL. The caller
 * releases it with nb_free().
 */
static BYTE *pt_get(pt_ext_fn ext, pt_table_fn plain, ULONG af, int cls)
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
static BOOL pt_tcp4(struct pt_list *l, HMODULE ip)
{
    pt_ext_fn ext = (pt_ext_fn)(void *)GetProcAddress(ip, "GetExtendedTcpTable");
    pt_stack_fn stack =
        (pt_stack_fn)(void *)GetProcAddress(ip, "AllocateAndGetTcpExTableFromStack");
    pt_table_fn plain = (pt_table_fn)(void *)GetProcAddress(ip, "GetTcpTable");
    BYTE *buf = NULL;
    DWORD n, i, stride = 24;
    BOOL heap = FALSE;

    if (ext != NULL) {
        buf = pt_get(ext, NULL, PT_AF_INET, PT_TCP_OWNER_PID_ALL);
    } else if (stack != NULL) {
        if (stack((PVOID *)&buf, TRUE, GetProcessHeap(), 0, PT_AF_INET) != NO_ERROR)
            buf = NULL;
        heap = TRUE;
    } else if (plain != NULL) {
        buf = pt_get(NULL, plain, 0, 0);
        stride = 20;
    }
    if (buf == NULL)
        return FALSE;
    /* Rows: state, local addr, local port, remote addr, remote port, [pid]. */
    memcpy(&n, buf, 4);
    for (i = 0; i < n; i++) {
        const BYTE *p = buf + 4 + i * stride;
        DWORD v[6];
        struct pt_row *r = pt_add(l);
        if (r == NULL)
            break;
        memcpy(v, p, stride);
        r->tcp = TRUE;
        r->state = v[0];
        memcpy(r->laddr, &v[1], 4);
        r->lport = pt_port(v[2]);
        memcpy(r->raddr, &v[3], 4);
        r->rport = r->state == PT_LISTEN ? 0 : pt_port(v[4]);
        r->pid = stride == 24 ? v[5] : PT_NO_PID;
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
static BOOL pt_udp4(struct pt_list *l, HMODULE ip)
{
    pt_ext_fn ext = (pt_ext_fn)(void *)GetProcAddress(ip, "GetExtendedUdpTable");
    pt_stack_fn stack =
        (pt_stack_fn)(void *)GetProcAddress(ip, "AllocateAndGetUdpExTableFromStack");
    pt_table_fn plain = (pt_table_fn)(void *)GetProcAddress(ip, "GetUdpTable");
    BYTE *buf = NULL;
    DWORD n, i, stride = 12;
    BOOL heap = FALSE;

    if (ext != NULL) {
        buf = pt_get(ext, NULL, PT_AF_INET, PT_UDP_OWNER_PID);
    } else if (stack != NULL) {
        if (stack((PVOID *)&buf, TRUE, GetProcessHeap(), 0, PT_AF_INET) != NO_ERROR)
            buf = NULL;
        heap = TRUE;
    } else if (plain != NULL) {
        buf = pt_get(NULL, plain, 0, 0);
        stride = 8;
    }
    if (buf == NULL)
        return FALSE;
    /* Rows: local addr, local port, [pid]. */
    memcpy(&n, buf, 4);
    for (i = 0; i < n; i++) {
        DWORD v[3];
        struct pt_row *r = pt_add(l);
        if (r == NULL)
            break;
        memcpy(v, buf + 4 + i * stride, stride);
        memcpy(r->laddr, &v[0], 4);
        r->lport = pt_port(v[1]);
        r->pid = stride == 12 ? v[2] : PT_NO_PID;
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
static void pt_v6(struct pt_list *l, HMODULE ip, const struct pt_opts *o)
{
    pt_ext_fn tcp = (pt_ext_fn)(void *)GetProcAddress(ip, "GetExtendedTcpTable");
    pt_ext_fn udp = (pt_ext_fn)(void *)GetProcAddress(ip, "GetExtendedUdpTable");
    BYTE *buf;
    DWORD n, i;

    /* TCP row: laddr[16], scope, lport, raddr[16], scope, rport, state, pid. */
    if (o->tcp && tcp != NULL &&
        (buf = pt_get(tcp, NULL, PT_AF_INET6, PT_TCP_OWNER_PID_ALL)) != NULL) {
        memcpy(&n, buf, 4);
        for (i = 0; i < n; i++) {
            const BYTE *p = buf + 4 + i * 56;
            DWORD v;
            struct pt_row *r = pt_add(l);
            if (r == NULL)
                break;
            r->tcp = r->v6 = TRUE;
            memcpy(r->laddr, p, 16);
            memcpy(&v, p + 20, 4);
            r->lport = pt_port(v);
            memcpy(r->raddr, p + 24, 16);
            memcpy(&r->state, p + 48, 4);
            memcpy(&v, p + 44, 4);
            r->rport = r->state == PT_LISTEN ? 0 : pt_port(v);
            memcpy(&r->pid, p + 52, 4);
        }
        nb_free(buf);
    }
    /* UDP row: laddr[16], scope, lport, pid. */
    if (o->udp && udp != NULL &&
        (buf = pt_get(udp, NULL, PT_AF_INET6, PT_UDP_OWNER_PID)) != NULL) {
        memcpy(&n, buf, 4);
        for (i = 0; i < n; i++) {
            const BYTE *p = buf + 4 + i * 28;
            DWORD v;
            struct pt_row *r = pt_add(l);
            if (r == NULL)
                break;
            r->v6 = TRUE;
            memcpy(r->laddr, p, 16);
            memcpy(&v, p + 20, 4);
            r->lport = pt_port(v);
            memcpy(&r->pid, p + 24, 4);
        }
        nb_free(buf);
    }
}

/*
 * Writes an address and a port as "a.b.c.d:port" or "[v6]:port" into
 * out. out must have space for 64 characters.
 */
static void pt_addr(const BYTE *a, BOOL v6, WORD port, char *out)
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
static const char *pt_state(DWORD s)
{
    static const char *const names[] = {"",           "CLOSED",     "LISTENING",
                                        "SYN_SENT",   "SYN_RCVD",   "ESTABLISHED",
                                        "FIN_WAIT1",  "FIN_WAIT2",  "CLOSE_WAIT",
                                        "CLOSING",    "LAST_ACK",   "TIME_WAIT",
                                        "DELETE_TCB"};
    return s < sizeof names / sizeof names[0] ? names[s] : "UNKNOWN";
}

/*
 * Writes the name of process pid into buf (size bytes), from the
 * snapshot.
 */
static void pt_proc_name(const struct nb_proclist *pl, DWORD pid, char *buf,
                         size_t size)
{
    DWORD i;

    if (pid == PT_NO_PID) {
        strcpy(buf, "-");
        return;
    }
    for (i = 0; i < pl->count; i++) {
        if (pl->procs[i].pid == pid) {
            nb_proc_display_name(&pl->procs[i], buf, size);
            return;
        }
    }
    strcpy(buf, "?");
}

/*
 * Entry function of the "ports" applet.
 */
int nb_applet_ports(int argc, char **argv)
{
    struct pt_opts o;
    struct pt_list l;
    struct nb_proclist pl;
    struct nb_getopt st;
    const char *filter = NULL;
    HMODULE ip;
    DWORD i;
    int c;

    memset(&o, 0, sizeof o);
    memset(&l, 0, sizeof l);
    memset(&pl, 0, sizeof pl);
    memset(&st, 0, sizeof st);
    while ((c = nb_getopt(argc, argv, "tulc", &st)) != -1) {
        switch (c) {
        case 't': o.tcp = TRUE; break;
        case 'u': o.udp = TRUE; break;
        case 'l': o.listen = TRUE; break;
        case 'c': o.csv = TRUE; break;
        default:
            pt_usage();
            return 2;
        }
    }
    if (st.index < argc)
        filter = argv[st.index];
    if (st.index + 1 < argc) {
        pt_usage();
        return 2;
    }
    if (!o.tcp && !o.udp)
        o.tcp = o.udp = TRUE;

    ip = LoadLibraryA("iphlpapi.dll");
    if (ip == NULL) {
        fprintf(stderr, "ports: this Windows does not have iphlpapi.dll\n");
        return 1;
    }
    if (o.tcp && !pt_tcp4(&l, ip))
        nb_win_error("ports", "cannot read the TCP table", GetLastError());
    if (o.udp && !pt_udp4(&l, ip))
        nb_win_error("ports", "cannot read the UDP table", GetLastError());
    pt_v6(&l, ip, &o);
    nb_proc_snapshot(&pl, FALSE);

    if (o.csv)
        printf("Protocol,LocalAddress,RemoteAddress,State,PID,Process\n");
    else
        printf("%-5s %-30s %-30s %-12s %6s  %s\n", "Proto", "Local Address",
               "Remote Address", "State", "PID", "Process");
    for (i = 0; i < l.count; i++) {
        const struct pt_row *r = &l.rows[i];
        char local[64], remote[64], name[MAX_PATH], pid[16];
        const char *proto = r->tcp ? (r->v6 ? "TCPV6" : "TCP") : (r->v6 ? "UDPV6" : "UDP");

        if (o.listen && r->tcp && r->state != PT_LISTEN)
            continue;
        pt_proc_name(&pl, r->pid, name, sizeof name);
        if (filter != NULL) {
            DWORD k;
            BOOL hit = FALSE;
            for (k = 0; k < pl.count && !hit; k++)
                hit = pl.procs[k].pid == r->pid && nb_proc_match(&pl.procs[k], filter, FALSE);
            if (!hit)
                continue;
        }
        pt_addr(r->laddr, r->v6, r->lport, local);
        if (r->tcp)
            pt_addr(r->raddr, r->v6, r->rport, remote);
        else
            strcpy(remote, "*:*");
        if (r->pid == PT_NO_PID)
            strcpy(pid, "-");
        else
            sprintf(pid, "%lu", (unsigned long)r->pid);
        if (o.csv)
            printf("%s,%s,%s,%s,%s,%s\n", proto, local, remote,
                   r->tcp ? pt_state(r->state) : "", pid, name);
        else
            printf("%-5s %-30s %-30s %-12s %6s  %s\n", proto, local, remote,
                   r->tcp ? pt_state(r->state) : "", pid, name);
    }
    nb_proc_free(&pl);
    nb_free(l.rows);
    return 0;
}
