/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * apphist.cpp - The data of the App history page of the taskmgr applet.
 *
 * Windows 11 reads its app history from the System Resource Usage
 * Monitor database, which older versions do not have. This applet keeps
 * its own history instead: for each program, the CPU time and the I/O
 * bytes of all its processes since the task manager started. The I/O
 * counters come from GetProcessIoCounters (Windows 2000 and later).
 * Windows 9x gives no CPU time and no I/O counters for each process, so
 * there the page shows only the number of processes.
 */
#include <string.h>

#include "../../lib/nbutil.h"
#include "apphist.h"

/* The last values of one process. */
struct tm_track {
    DWORD pid;
    ULONGLONG create;
    char name[MAX_PATH];
    ULONGLONG cpu, read, write; /* Values at the last update. */
    BOOL seen;
};

/* IO_COUNTERS. */
struct tm_io {
    ULONGLONG read_ops, write_ops, other_ops;
    ULONGLONG read_bytes, write_bytes, other_bytes;
};

static struct tm_track *tm_tracks;
static int tm_ntracks;
static struct tm_app_usage *tm_apps;
static int tm_napps;
static SYSTEMTIME tm_since;
static BOOL tm_started;

/*
 * Reads the I/O byte counters of a process. Returns FALSE if Windows
 * does not give them.
 */
static BOOL tm_io_bytes(DWORD pid, ULONGLONG *read, ULONGLONG *write)
{
    typedef BOOL(WINAPI * io_fn)(HANDLE, struct tm_io *);
    static io_fn io;
    static BOOL looked;
    struct tm_io c;
    HANDLE h;
    BOOL ok;

    if (!looked) {
        io = (io_fn)(void *)nb_proc("kernel32.dll", "GetProcessIoCounters");
        looked = TRUE;
    }
    if (io == NULL || pid == 0)
        return FALSE;
    h = OpenProcess(0x1000 /* PROCESS_QUERY_LIMITED_INFORMATION */, FALSE, pid);
    if (h == NULL)
        h = OpenProcess(PROCESS_QUERY_INFORMATION, FALSE, pid);
    if (h == NULL)
        return FALSE;
    memset(&c, 0, sizeof c);
    ok = io(h, &c);
    CloseHandle(h);
    if (ok) {
        *read = c.read_bytes;
        *write = c.write_bytes;
    }
    return ok;
}

/*
 * Returns the usage entry of a program, and adds it if it is not there.
 * Returns NULL if there is not sufficient memory.
 */
static struct tm_app_usage *tm_app(const char *name)
{
    struct tm_app_usage *a;
    int i;
    for (i = 0; i < tm_napps; i++)
        if (_stricmp(tm_apps[i].name, name) == 0)
            return &tm_apps[i];
    a = (struct tm_app_usage *)nb_realloc(tm_apps, (size_t)(tm_napps + 1) * sizeof *tm_apps);
    if (a == NULL)
        return NULL;
    tm_apps = a;
    memset(&tm_apps[tm_napps], 0, sizeof *tm_apps);
    lstrcpynA(tm_apps[tm_napps].name, name, MAX_PATH);
    return &tm_apps[tm_napps++];
}

/*
 * Adds the change since the last call for each process of the snapshot.
 * Processes that stopped keep their totals. At the first call, the
 * function records the start values, so the totals count only the use
 * after that call.
 */
void tm_hist_update(const struct nb_proclist *pl)
{
    BOOL first = !tm_started;
    DWORD i;
    int t;

    if (first) {
        GetLocalTime(&tm_since);
        tm_started = TRUE;
    }
    for (t = 0; t < tm_ntracks; t++)
        tm_tracks[t].seen = FALSE;
    for (t = 0; t < tm_napps; t++)
        tm_apps[t].running = 0;

    for (i = 0; i < pl->count; i++) {
        const struct nb_proc *p = &pl->procs[i];
        struct tm_track *tr = NULL;
        struct tm_app_usage *app;
        ULONGLONG cpu = p->kernel + p->user, rd = 0, wr = 0;
        BOOL new_proc;

        if (p->pid == 0 || p->name[0] == '\0')
            continue; /* The Idle process is not a program. */
        for (t = 0; t < tm_ntracks; t++) {
            if (tm_tracks[t].pid == p->pid && tm_tracks[t].create == p->create) {
                tr = &tm_tracks[t];
                break;
            }
        }
        new_proc = tr == NULL;
        if (new_proc) {
            struct tm_track *n =
                (struct tm_track *)nb_realloc(tm_tracks, (size_t)(tm_ntracks + 1) * sizeof *n);
            if (n == NULL)
                continue;
            tm_tracks = n;
            tr = &tm_tracks[tm_ntracks++];
            memset(tr, 0, sizeof *tr);
            tr->pid = p->pid;
            tr->create = p->create;
            lstrcpynA(tr->name, p->name, MAX_PATH);
        }
        tr->seen = TRUE;
        tm_io_bytes(p->pid, &rd, &wr);
        app = tm_app(tr->name);
        if (app == NULL)
            continue;
        app->running++;
        /* A process that ran before the first update counts only from
         * there. A later process counts from its start. */
        if (!new_proc || !first) {
            ULONGLONG base_cpu = new_proc ? 0 : tr->cpu;
            ULONGLONG base_rd = new_proc ? 0 : tr->read;
            ULONGLONG base_wr = new_proc ? 0 : tr->write;
            if (cpu >= base_cpu)
                app->cpu += cpu - base_cpu;
            if (rd >= base_rd)
                app->read += rd - base_rd;
            if (wr >= base_wr)
                app->write += wr - base_wr;
        }
        tr->cpu = cpu;
        tr->read = rd;
        tr->write = wr;
    }

    /* Forget the processes that stopped; their use stays in the totals. */
    for (t = 0; t < tm_ntracks;) {
        if (!tm_tracks[t].seen) {
            tm_tracks[t] = tm_tracks[tm_ntracks - 1];
            tm_ntracks--;
        } else {
            t++;
        }
    }
}

/*
 * Returns the number of programs, and sets *list to the usage of each.
 * The list stays valid until the next call of tm_hist_update.
 */
int tm_hist_list(const struct tm_app_usage **list)
{
    *list = tm_apps;
    return tm_napps;
}

/*
 * Returns the local time of the first call of tm_hist_update.
 */
const SYSTEMTIME *tm_hist_since(void)
{
    return &tm_since;
}
