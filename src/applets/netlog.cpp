/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * netlog.cpp - The "netlog" applet. Watches the TCP connections and
 * writes a line each time a connection opens or closes.
 *
 * The functions are the same as those of NetworkConnectLog.
 *
 * Usage: netlog [-i ms] [-t seconds] [-a] [-c] [name | pid]
 *   -i  Read the TCP table at this interval. The default is 500 ms.
 *   -t  Stop after this number of seconds. The default is until CTRL+C.
 *   -a  First write the connections that are open now.
 *   -c  Write CSV.
 *   name | pid  Log only the connections of these processes.
 *
 * The applet logs TCP connections to remote computers (not listening
 * ports, and not the TIME_WAIT state). A connection that opens and
 * closes between two reads does not show. The applet uses
 * IPHLPAPI.DLL (Windows 98, NT 4.0 SP4 and later); the process names
 * need Windows XP SP2 or later.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbnet.h"
#include "../lib/nbproc.h"
#include "../lib/nbutil.h"

#define NL_TIME_WAIT 11

/* The settings and the last table. */
static struct {
    BOOL csv;
    const char *filter;
    struct nb_connlist last;
    struct nb_proclist procs;
    volatile LONG stop;
} nl;

/*
 * Returns TRUE if two rows are the same connection.
 */
static BOOL nl_same(const struct nb_conn *a, const struct nb_conn *b)
{
    return a->v6 == b->v6 && a->lport == b->lport && a->rport == b->rport &&
           a->pid == b->pid && memcmp(a->laddr, b->laddr, 16) == 0 &&
           memcmp(a->raddr, b->raddr, 16) == 0;
}

/*
 * Returns TRUE if a row is a connection that the applet logs.
 */
static BOOL nl_wanted(const struct nb_conn *r)
{
    DWORD i;

    if (!r->tcp || r->state == NB_CONN_LISTEN || r->state == NL_TIME_WAIT || r->rport == 0)
        return FALSE;
    if (nl.filter == NULL)
        return TRUE;
    for (i = 0; i < nl.procs.count; i++)
        if (nl.procs.procs[i].pid == r->pid && nb_proc_match(&nl.procs.procs[i], nl.filter, FALSE))
            return TRUE;
    return FALSE;
}

/*
 * Returns TRUE if list l has a wanted connection that is the same as r.
 */
static BOOL nl_has(const struct nb_connlist *l, const struct nb_conn *r)
{
    DWORD i;
    for (i = 0; i < l->count; i++)
        if (nl_same(&l->rows[i], r) && nl_wanted(&l->rows[i]))
            return TRUE;
    return FALSE;
}

/*
 * Writes one event: "Opened" or "Closed" and the connection.
 */
static void nl_event(const char *what, const struct nb_conn *r)
{
    char when[32], local[64], remote[64], pid[16], name[MAX_PATH];
    FILETIME ft;
    ULONGLONG now = nb_now();
    DWORD i;

    ft.dwLowDateTime = (DWORD)now;
    ft.dwHighDateTime = (DWORD)(now >> 32);
    nb_format_filetime(&ft, when);
    nb_conn_addr(r->laddr, r->v6, r->lport, local);
    nb_conn_addr(r->raddr, r->v6, r->rport, remote);
    lstrcpyA(name, "-");
    lstrcpyA(pid, "-");
    if (r->pid != NB_CONN_NO_PID) {
        sprintf(pid, "%lu", (unsigned long)r->pid);
        lstrcpyA(name, "?");
        for (i = 0; i < nl.procs.count; i++)
            if (nl.procs.procs[i].pid == r->pid)
                nb_proc_display_name(&nl.procs.procs[i], name, sizeof name);
    }
    if (nl.csv) {
        nb_csv_field(when, FALSE);
        nb_csv_field(what, FALSE);
        nb_csv_field(local, FALSE);
        nb_csv_field(remote, FALSE);
        nb_csv_field(pid, FALSE);
        nb_csv_field(name, TRUE);
    } else {
        printf("%s %-6s %-30s %-30s %6s  %s\n", when, what, local, remote, pid, name);
    }
    fflush(stdout);
}

/*
 * Console control function: asks the loop to stop on CTRL+C.
 */
static BOOL WINAPI nl_ctrl(DWORD type)
{
    (void)type;
    InterlockedExchange(&nl.stop, 1);
    return TRUE;
}

/*
 * Reads the table and writes the connections that opened or closed
 * since the last read. With first TRUE, the open connections only
 * become the start state, unless show is TRUE. Returns a Windows error.
 */
static DWORD nl_step(BOOL first, BOOL show)
{
    struct nb_connlist now;
    DWORD i, err;

    memset(&now, 0, sizeof now);
    err = nb_conn_table(&now, TRUE, FALSE);
    if (err == ERROR_MOD_NOT_FOUND) {
        nb_conn_free(&now);
        return err;
    }
    nb_proc_free(&nl.procs);
    nb_proc_snapshot(&nl.procs, FALSE);
    for (i = 0; i < now.count; i++)
        if (nl_wanted(&now.rows[i]) && ((first && show) || (!first && !nl_has(&nl.last, &now.rows[i]))))
            nl_event(first ? "Open" : "Opened", &now.rows[i]);
    for (i = 0; !first && i < nl.last.count; i++)
        if (nl_wanted(&nl.last.rows[i]) && !nl_has(&now, &nl.last.rows[i]))
            nl_event("Closed", &nl.last.rows[i]);
    nb_conn_free(&nl.last);
    nl.last = now;
    return NO_ERROR;
}

/*
 * Entry function of the "netlog" applet.
 */
int nb_applet_netlog(int argc, char **argv)
{
    unsigned long interval = 500, seconds = 0;
    struct nb_getopt go;
    BOOL show = FALSE;
    ULONGLONG end;
    int c;

    memset(&nl, 0, sizeof nl);
    memset(&go, 0, sizeof go);
    while ((c = nb_getopt(argc, argv, "i:t:ac", &go)) != -1) {
        if (c == 'a')
            show = TRUE;
        else if (c == 'c')
            nl.csv = TRUE;
        else if (c == 'i' && nb_parse_ulong(go.arg, &interval) && interval >= 50)
            ;
        else if (c == 't' && nb_parse_ulong(go.arg, &seconds))
            ;
        else {
            fprintf(stderr, "Usage: netlog [-i ms] [-t seconds] [-a] [-c] [name | pid]\n");
            return 2;
        }
    }
    if (argc - go.index > 1) {
        fprintf(stderr, "Usage: netlog [-i ms] [-t seconds] [-a] [-c] [name | pid]\n");
        return 2;
    }
    if (go.index < argc)
        nl.filter = argv[go.index];
    if (nl.csv)
        printf("\"Time\",\"Event\",\"Local Address\",\"Remote Address\",\"PID\",\"Process\"\n");
    if (nl_step(TRUE, show) == ERROR_MOD_NOT_FOUND) {
        fprintf(stderr, "netlog: this Windows does not have iphlpapi.dll\n");
        return 1;
    }
    SetConsoleCtrlHandler(nl_ctrl, TRUE);
    end = seconds != 0 ? nb_now() + (ULONGLONG)seconds * 10000000ULL : 0;
    while (nl.stop == 0 && (end == 0 || nb_now() < end)) {
        Sleep(interval);
        nl_step(FALSE, FALSE);
    }
    SetConsoleCtrlHandler(nl_ctrl, FALSE);
    nb_conn_free(&nl.last);
    nb_proc_free(&nl.procs);
    return 0;
}
