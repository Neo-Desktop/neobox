/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * ps.cpp - The "ps" applet. Shows processes, threads and memory.
 *
 * The functions and the output format are the same as those of PsList.
 *
 * Usage: ps [-d] [-m] [-x] [-t] [-e] [name | pid]
 *   -d  Show the threads of each process.
 *   -m  Show the memory data of each process.
 *   -x  Show the process, memory and thread data.
 *   -t  Show the process tree.
 *   -e  The name must be the full process name.
 *
 * Windows 9x does not give times, memory or handle counts. The applet
 * shows "-" for these values on 9x.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbproc.h"
#include "../lib/nbutil.h"

/* Options of the applet. */
struct ps_opts {
    BOOL threads; /* -d */
    BOOL memory;  /* -m */
    BOOL procs;   /* Show the process table. */
    BOOL tree;    /* -t */
    BOOL exact;   /* -e */
    const char *pattern;
};

/*
 * Writes the usage text to standard error.
 */
static void ps_usage(void)
{
    fprintf(stderr,
            "Usage: ps [-d] [-m] [-x] [-t] [-e] [name | pid]\n"
            "  -d  Show thread detail.\n"
            "  -m  Show memory detail.\n"
            "  -x  Show processes, memory and threads.\n"
            "  -t  Show the process tree.\n"
            "  -e  Match the full process name only.\n");
}

/*
 * Writes a number of bytes as kilobytes into buf, or "-" if the
 * snapshot has no memory data.
 */
static void ps_kb(const struct nb_proclist *pl, ULONGLONG bytes, char *buf)
{
    if (!pl->detailed)
        lstrcpyA(buf, "-");
    else
        sprintf(buf, "%lu", (unsigned long)(bytes / 1024ULL));
}

/*
 * Writes the time since a creation time into buf, or "-" if it is not
 * known. Process 0 (Idle) has no creation time; it uses the uptime.
 */
static void ps_elapsed(const struct nb_proclist *pl, const struct nb_proc *p,
                       ULONGLONG create, char *buf)
{
    ULONGLONG now = nb_now();

    if (!pl->detailed) {
        lstrcpyA(buf, "-");
    } else if (create == 0 || create > now) {
        nb_format_span(nb_uptime_ms() * 10000ULL, buf);
        (void)p;
    } else {
        nb_format_span(now - create, buf);
    }
}

/*
 * Writes the default process table: name, ID, priority, threads,
 * handles, private bytes, CPU time and elapsed time.
 */
static void ps_print_procs(const struct nb_proclist *pl, const struct ps_opts *o)
{
    DWORD i;
    char name[MAX_PATH], hnd[16], priv[24], cpu[32], el[32];

    printf("%-15s %6s %3s %4s %5s %8s %15s %15s\n", "Name", "Pid", "Pri",
           "Thd", "Hnd", "Priv", "CPU Time", "Elapsed Time");
    for (i = 0; i < pl->count; i++) {
        const struct nb_proc *p = &pl->procs[i];
        if (o->pattern != NULL && !nb_proc_match(p, o->pattern, o->exact))
            continue;
        nb_proc_display_name(p, name, sizeof name);
        if (pl->detailed) {
            sprintf(hnd, "%lu", (unsigned long)p->handles);
            nb_format_span(p->kernel + p->user, cpu);
        } else {
            lstrcpyA(hnd, "-");
            lstrcpyA(cpu, "-");
        }
        ps_kb(pl, p->priv, priv);
        ps_elapsed(pl, p, p->create, el);
        printf("%-15.15s %6lu %3ld %4lu %5s %8s %15s %15s\n", name,
               (unsigned long)p->pid, (long)p->pri, (unsigned long)p->nthreads,
               hnd, priv, cpu, el);
    }
}

/*
 * Writes the memory table: virtual size, working set, private bytes,
 * peak private bytes, page faults, nonpaged pool and paged pool, in KB.
 */
static void ps_print_memory(const struct nb_proclist *pl, const struct ps_opts *o)
{
    DWORD i;
    char name[MAX_PATH], vm[24], ws[24], pv[24], pk[24], nonp[24], page[24];

    printf("%-15s %6s %8s %8s %8s %8s %8s %6s %6s\n", "Name", "Pid", "VM",
           "WS", "Priv", "Priv Pk", "Faults", "NonP", "Page");
    for (i = 0; i < pl->count; i++) {
        const struct nb_proc *p = &pl->procs[i];
        if (o->pattern != NULL && !nb_proc_match(p, o->pattern, o->exact))
            continue;
        nb_proc_display_name(p, name, sizeof name);
        ps_kb(pl, p->virt, vm);
        ps_kb(pl, p->ws, ws);
        ps_kb(pl, p->priv, pv);
        ps_kb(pl, p->peak_priv, pk);
        ps_kb(pl, p->nonpaged, nonp);
        ps_kb(pl, p->paged, page);
        if (pl->detailed)
            printf("%-15.15s %6lu %8s %8s %8s %8s %8lu %6s %6s\n", name,
                   (unsigned long)p->pid, vm, ws, pv, pk, (unsigned long)p->faults,
                   nonp, page);
        else
            printf("%-15.15s %6lu %8s %8s %8s %8s %8s %6s %6s\n", name,
                   (unsigned long)p->pid, vm, ws, pv, pk, "-", nonp, page);
    }
}

/*
 * Returns the name of a thread state. For a waiting thread, the name
 * includes the wait reason.
 */
static const char *ps_state_name(ULONG state, ULONG reason, char *buf)
{
    static const char *const states[] = {"Initialized", "Ready", "Running",
                                         "Standby", "Terminated", "Wait",
                                         "Transition", "DeferredReady"};
    static const char *const reasons[] = {
        "Executive", "FreePage", "PageIn", "PoolAlloc", "DelayExec",
        "Suspended", "UserReq", "Executive", "FreePage", "PageIn",
        "PoolAlloc", "DelayExec", "Suspended", "UserReq", "EventPair",
        "Queue", "LpcRecv", "LpcReply", "VirtMem", "PageOut",
        "Rendezvous", "Keyed", "Terminated", "Process", "Alert"};

    if (state == 5) {
        sprintf(buf, "Wait:%s",
                reason < sizeof reasons / sizeof reasons[0] ? reasons[reason] : "Other");
        return buf;
    }
    if (state < sizeof states / sizeof states[0])
        return states[state];
    return "Unknown";
}

/*
 * Writes the thread table of each process: thread ID, priority,
 * context switches, state, user time, kernel time and elapsed time.
 */
static void ps_print_threads(const struct nb_proclist *pl, const struct ps_opts *o)
{
    DWORD i, j;
    char name[MAX_PATH], st[48], ut[32], kt[32], el[32];

    for (i = 0; i < pl->count; i++) {
        const struct nb_proc *p = &pl->procs[i];
        if (o->pattern != NULL && !nb_proc_match(p, o->pattern, o->exact))
            continue;
        nb_proc_display_name(p, name, sizeof name);
        printf("%s %lu:\n", name, (unsigned long)p->pid);
        printf("%6s %3s %10s %18s %13s %13s %15s\n", "Tid", "Pri", "Cswtch",
               "State", "User Time", "Kernel Time", "Elapsed Time");
        for (j = 0; j < p->thread_count; j++) {
            const struct nb_thread *t = &p->threads[j];
            if (pl->detailed) {
                nb_format_span(t->user, ut);
                nb_format_span(t->kernel, kt);
                ps_elapsed(pl, p, t->create, el);
                printf("%6lu %3ld %10lu %18s %13s %13s %15s\n", (unsigned long)t->tid,
                       (long)t->pri, (unsigned long)t->cswitch,
                       ps_state_name(t->state, t->wait_reason, st), ut, kt, el);
            } else {
                printf("%6lu %3ld %10s %18s %13s %13s %15s\n", (unsigned long)t->tid,
                       (long)t->pri, "-", "-", "-", "-", "-");
            }
        }
        printf("\n");
    }
}

/*
 * Returns TRUE if process c is a child of process p. A parent must
 * start before its child. This test finds process IDs that Windows
 * used again.
 */
static BOOL ps_is_child(const struct nb_proclist *pl, const struct nb_proc *p,
                        const struct nb_proc *c)
{
    if (c->ppid != p->pid || c == p || c->pid == 0)
        return FALSE;
    if (pl->detailed && p->create != 0 && c->create != 0 && p->create > c->create)
        return FALSE;
    return TRUE;
}

/*
 * Writes one process of the tree and, below it, its children. depth is
 * the level in the tree. The depth limit stops a loop in bad data.
 */
static void ps_print_tree_node(const struct nb_proclist *pl, const struct nb_proc *p,
                               int depth)
{
    DWORD i;
    char name[MAX_PATH], label[MAX_PATH + 64], hnd[16], vm[24], ws[24], pv[24];

    nb_proc_display_name(p, name, sizeof name);
    sprintf(label, "%*s%s", depth * 2, "", name);
    if (pl->detailed)
        sprintf(hnd, "%lu", (unsigned long)p->handles);
    else
        lstrcpyA(hnd, "-");
    ps_kb(pl, p->virt, vm);
    ps_kb(pl, p->ws, ws);
    ps_kb(pl, p->priv, pv);
    printf("%-30.30s %6lu %3ld %4lu %5s %9s %8s %8s\n", label, (unsigned long)p->pid,
           (long)p->pri, (unsigned long)p->nthreads, hnd, vm, ws, pv);
    if (depth > 64)
        return;
    for (i = 0; i < pl->count; i++) {
        if (ps_is_child(pl, p, &pl->procs[i]))
            ps_print_tree_node(pl, &pl->procs[i], depth + 1);
    }
}

/*
 * Writes the process tree. A process is a root if no other process in
 * the snapshot is its parent.
 */
static void ps_print_tree(const struct nb_proclist *pl)
{
    DWORD i, j;

    printf("%-30s %6s %3s %4s %5s %9s %8s %8s\n", "Name", "Pid", "Pri", "Thd",
           "Hnd", "VM", "WS", "Priv");
    for (i = 0; i < pl->count; i++) {
        BOOL root = TRUE;
        for (j = 0; j < pl->count; j++) {
            if (ps_is_child(pl, &pl->procs[j], &pl->procs[i])) {
                root = FALSE;
                break;
            }
        }
        if (root)
            ps_print_tree_node(pl, &pl->procs[i], 0);
    }
}

/*
 * Entry function of the "ps" applet. Reads the options, makes a
 * snapshot and writes the tables.
 */
int nb_applet_ps(int argc, char **argv)
{
    struct nb_getopt g;
    struct ps_opts o;
    struct nb_proclist pl;
    char computer[MAX_COMPUTERNAME_LENGTH + 1];
    DWORD len = sizeof computer;
    DWORD rc, i;
    BOOL found = FALSE;
    int c;

    memset(&g, 0, sizeof g);
    memset(&o, 0, sizeof o);
    while ((c = nb_getopt(argc, argv, "dmxteh?", &g)) != -1) {
        switch (c) {
        case 'd': o.threads = TRUE; break;
        case 'm': o.memory = TRUE; break;
        case 'x': o.threads = o.memory = o.procs = TRUE; break;
        case 't': o.tree = TRUE; break;
        case 'e': o.exact = TRUE; break;
        default: ps_usage(); return c == 'h' ? 0 : 1;
        }
    }
    if (g.index < argc) {
        o.pattern = argv[g.index];
        if (o.pattern[0] == '\\' && o.pattern[1] == '\\') {
            fprintf(stderr, "ps: remote computers are not supported yet\n");
            return 1;
        }
    }
    if (!o.threads && !o.memory && !o.tree)
        o.procs = TRUE;

    nb_enable_privilege("SeDebugPrivilege");
    rc = nb_proc_snapshot(&pl, o.threads);
    if (rc != 0) {
        nb_win_error("ps", "cannot read the process list", rc);
        return 1;
    }
    if (o.pattern != NULL) {
        for (i = 0; i < pl.count; i++)
            found = found || nb_proc_match(&pl.procs[i], o.pattern, o.exact);
        if (!found) {
            fprintf(stderr, "ps: process %s was not found\n", o.pattern);
            nb_proc_free(&pl);
            return 1;
        }
    }

    if (!GetComputerNameA(computer, &len))
        lstrcpyA(computer, "this computer");
    if (o.tree) {
        printf("Process tree for %s:\n\n", computer);
        ps_print_tree(&pl);
        printf("\n");
    }
    if (o.procs) {
        printf("Process information for %s:\n\n", computer);
        ps_print_procs(&pl, &o);
        printf("\n");
    }
    if (o.memory) {
        printf("Process memory detail for %s:\n\n", computer);
        ps_print_memory(&pl, &o);
        printf("\n");
    }
    if (o.threads) {
        printf("Thread detail for %s:\n\n", computer);
        ps_print_threads(&pl, &o);
    }
    nb_proc_free(&pl);
    return 0;
}
