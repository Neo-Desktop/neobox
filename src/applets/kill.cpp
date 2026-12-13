/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * kill.cpp - The "kill" applet. Stops processes by name or ID.
 *
 * The functions are the same as those of PsKill.
 *
 * Usage: kill [-t] name | pid ...
 *   -t  Also stop all child processes (the process tree).
 *
 * A name stops all processes with that name. The comparison ignores
 * case and ".exe".
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbproc.h"
#include "../lib/nbutil.h"

/*
 * Writes the usage text to standard error.
 */
static void kill_usage(void)
{
    fprintf(stderr, "Usage: kill [-t] name | pid ...\n"
                    "  -t  Also stop the child processes (process tree).\n");
}

/*
 * Stops one process. Returns TRUE if Windows stopped it.
 */
static BOOL kill_one(const struct nb_proc *p)
{
    char name[MAX_PATH];
    HANDLE h;
    BOOL ok;

    nb_proc_display_name(p, name, sizeof name);
    if (p->pid == GetCurrentProcessId()) {
        fprintf(stderr, "kill: %s (%lu): this is the kill process itself\n", name,
                (unsigned long)p->pid);
        return FALSE;
    }
    h = OpenProcess(PROCESS_TERMINATE, FALSE, p->pid);
    if (h == NULL) {
        char text[MAX_PATH + 64];
        sprintf(text, "cannot open %s (%lu)", name, (unsigned long)p->pid);
        nb_win_error("kill", text, GetLastError());
        return FALSE;
    }
    ok = TerminateProcess(h, 1);
    if (!ok) {
        char text[MAX_PATH + 64];
        sprintf(text, "cannot stop %s (%lu)", name, (unsigned long)p->pid);
        nb_win_error("kill", text, GetLastError());
    } else {
        printf("Process %s (%lu) killed.\n", name, (unsigned long)p->pid);
    }
    CloseHandle(h);
    return ok;
}

/*
 * Stops the children of process p, and their children, before p.
 * depth stops a loop in bad data. Returns the number of failures.
 */
static int kill_tree(const struct nb_proclist *pl, const struct nb_proc *p, int depth)
{
    DWORD i;
    int failures = 0;

    if (depth < 64) {
        for (i = 0; i < pl->count; i++) {
            const struct nb_proc *c = &pl->procs[i];
            if (c->ppid != p->pid || c == p || c->pid == 0)
                continue;
            /* A parent must start before its child. */
            if (pl->detailed && p->create != 0 && c->create != 0 && p->create > c->create)
                continue;
            failures += kill_tree(pl, c, depth + 1);
        }
    }
    return failures + (kill_one(p) ? 0 : 1);
}

/*
 * Entry function of the "kill" applet. Stops each process that the
 * arguments name. Returns 0 if all processes stopped, else 1.
 */
int nb_applet_kill(int argc, char **argv)
{
    struct nb_getopt g;
    struct nb_proclist pl;
    BOOL tree = FALSE;
    int failures = 0;
    DWORD rc, i;
    int c, a;

    memset(&g, 0, sizeof g);
    while ((c = nb_getopt(argc, argv, "th?", &g)) != -1) {
        if (c == 't') {
            tree = TRUE;
        } else {
            kill_usage();
            return c == 'h' ? 0 : 1;
        }
    }
    if (g.index >= argc) {
        kill_usage();
        return 1;
    }

    nb_enable_privilege("SeDebugPrivilege");
    rc = nb_proc_snapshot(&pl, FALSE);
    if (rc != 0) {
        nb_win_error("kill", "cannot read the process list", rc);
        return 1;
    }
    for (a = g.index; a < argc; a++) {
        BOOL found = FALSE;
        if (argv[a][0] == '\\' && argv[a][1] == '\\') {
            fprintf(stderr, "kill: remote computers are not supported yet\n");
            failures++;
            continue;
        }
        for (i = 0; i < pl.count; i++) {
            if (!nb_proc_match(&pl.procs[i], argv[a], TRUE))
                continue;
            found = TRUE;
            failures += tree ? kill_tree(&pl, &pl.procs[i], 0)
                             : (kill_one(&pl.procs[i]) ? 0 : 1);
        }
        if (!found) {
            fprintf(stderr, "kill: process %s was not found\n", argv[a]);
            failures++;
        }
    }
    nb_proc_free(&pl);
    return failures == 0 ? 0 : 1;
}
