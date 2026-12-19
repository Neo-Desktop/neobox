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
#include "../lib/nbnet.h"
#include "../lib/nbutil.h"

/* Options of the applet. */
struct pt_opts {
    BOOL tcp;              /* Show TCP. */
    BOOL udp;              /* Show UDP. */
    BOOL listen;           /* Show only listening TCP ports. */
    BOOL csv;              /* Write CSV. */
};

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
 * Writes the name of process pid into buf (size bytes), from the
 * snapshot.
 */
static void pt_proc_name(const struct nb_proclist *pl, DWORD pid, char *buf,
                         size_t size)
{
    DWORD i;

    if (pid == NB_CONN_NO_PID) {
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
    struct nb_connlist l;
    struct nb_proclist pl;
    struct nb_getopt st;
    const char *filter = NULL;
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

    i = nb_conn_table(&l, o.tcp, o.udp);
    if (i == ERROR_MOD_NOT_FOUND) {
        fprintf(stderr, "ports: this Windows does not have iphlpapi.dll\n");
        return 1;
    }
    if (i != NO_ERROR)
        nb_win_error("ports", "cannot read the connection table", i);
    nb_proc_snapshot(&pl, FALSE);

    if (o.csv)
        printf("Protocol,LocalAddress,RemoteAddress,State,PID,Process\n");
    else
        printf("%-5s %-30s %-30s %-12s %6s  %s\n", "Proto", "Local Address",
               "Remote Address", "State", "PID", "Process");
    for (i = 0; i < l.count; i++) {
        const struct nb_conn *r = &l.rows[i];
        char local[64], remote[64], name[MAX_PATH], pid[16];
        const char *proto = r->tcp ? (r->v6 ? "TCPV6" : "TCP") : (r->v6 ? "UDPV6" : "UDP");

        if (o.listen && r->tcp && r->state != NB_CONN_LISTEN)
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
        nb_conn_addr(r->laddr, r->v6, r->lport, local);
        if (r->tcp)
            nb_conn_addr(r->raddr, r->v6, r->rport, remote);
        else
            strcpy(remote, "*:*");
        if (r->pid == NB_CONN_NO_PID)
            strcpy(pid, "-");
        else
            sprintf(pid, "%lu", (unsigned long)r->pid);
        if (o.csv)
            printf("%s,%s,%s,%s,%s,%s\n", proto, local, remote,
                   r->tcp ? nb_conn_state(r->state) : "", pid, name);
        else
            printf("%-5s %-30s %-30s %-12s %6s  %s\n", proto, local, remote,
                   r->tcp ? nb_conn_state(r->state) : "", pid, name);
    }
    nb_proc_free(&pl);
    nb_conn_free(&l);
    return 0;
}
