/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * kmon.cpp - The "kmon" applet. Records the process, thread, image and
 * registry events of the whole system while they occur.
 *
 * The functions are a part of those of Process Monitor (process,
 * image and registry events) and Sysmon (process start with parent,
 * image load), from the neobox kernel driver.
 *
 * Usage: kmon [-e events] [-d seconds] [-c] [name | pid]
 *   -e  The events: p (process start and exit), t (threads), i (image
 *       loads), r (registry changes). The default is pir.
 *   -d  Stop after this number of seconds. The default is until CTRL+C.
 *   -c  Write CSV.
 *   name | pid  Show only the events of these processes.
 *
 * The registry events are value writes and deletes, key creates and
 * key deletes (Windows XP and later). The driver keeps 2048 events
 * between two reads; a "lost" line shows events that did not fit.
 * File events need a file system filter, which neobox does not have
 * yet. The applet needs an administrator and the neobox driver (refer
 * to "kdriver").
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbkdrv.h"
#include "../lib/nbproc.h"
#include "../lib/nbutil.h"

#define KM_MAX_NAMES 4096

/* A process ID and the name of its program. */
struct km_name {
    DWORD pid;
    char name[64];
};

/* The settings and the known process names. */
static struct {
    BOOL csv;
    const char *filter;
    unsigned long filter_pid;
    struct km_name names[KM_MAX_NAMES];
    int nnames;
    volatile LONG stop;
    struct nbk_event events[256];
} km;

/*
 * Console control function: stops the applet on CTRL+C.
 */
static BOOL WINAPI km_ctrl(DWORD type)
{
    (void)type;
    InterlockedExchange(&km.stop, 1);
    return TRUE;
}

/*
 * Returns the known name of a process, or NULL.
 */
static const char *km_name_of(DWORD pid)
{
    int i;
    for (i = km.nnames - 1; i >= 0; i--)
        if (km.names[i].pid == pid)
            return km.names[i].name;
    return NULL;
}

/*
 * Sets the name of a process. A process ID that Windows uses again
 * gets the new name.
 */
static void km_set_name(DWORD pid, const char *name)
{
    int i;

    for (i = 0; i < km.nnames; i++) {
        if (km.names[i].pid == pid) {
            lstrcpynA(km.names[i].name, name, sizeof km.names[i].name);
            return;
        }
    }
    if (km.nnames == KM_MAX_NAMES) {
        memmove(km.names, km.names + 1, sizeof km.names[0] * (KM_MAX_NAMES - 1));
        km.nnames--;
    }
    km.names[km.nnames].pid = pid;
    lstrcpynA(km.names[km.nnames].name, name, sizeof km.names[0].name);
    km.nnames++;
}

/*
 * Reads the names of the processes that run now.
 */
static void km_snapshot(void)
{
    struct nb_proclist pl;
    DWORD i;

    memset(&pl, 0, sizeof pl);
    if (nb_proc_snapshot(&pl, FALSE) != 0)
        return;
    for (i = 0; i < pl.count; i++)
        km_set_name(pl.procs[i].pid, pl.procs[i].name);
    nb_proc_free(&pl);
}

/*
 * Returns TRUE if the event passes the process filter.
 */
static BOOL km_wanted(const struct nbk_event *e, const char *name)
{
    if (km.filter == NULL)
        return TRUE;
    if (km.filter_pid != 0)
        return e->pid == km.filter_pid || e->ppid == km.filter_pid;
    return name != NULL && nb_contains(name, km.filter);
}

/*
 * Returns the name of an event kind.
 */
static const char *km_kind(unsigned long kind)
{
    static const char *const names[] = {"",           "ProcessStart",   "ProcessExit",
                                        "ThreadStart", "ThreadExit",    "ImageLoad",
                                        "RegSetValue", "RegDeleteValue", "RegCreateKey",
                                        "RegDeleteKey", "Lost"};
    return kind < sizeof names / sizeof names[0] ? names[kind] : "?";
}

/*
 * Writes one event.
 */
static void km_print(const struct nbk_event *e)
{
    char when[32], text[NBK_TEXT * 3], detail[NBK_TEXT * 3 + 64], pid[16];
    const char *name;
    FILETIME ft;

    if (e->kind == NBK_EV_IMAGE_LOAD && e->pid != 0 && e->text[0] != 0) {
        /* The first image of a new process is its program. */
        nb_wide_to_ansi((const WCHAR *)e->text, -1, text, sizeof text);
        if (km_name_of(e->pid) == NULL || strstr(text, ".exe") != NULL ||
            strstr(text, ".EXE") != NULL) {
            const char *base = nb_base_name(text);
            if (km_name_of(e->pid) == NULL || lstrcmpiA(km_name_of(e->pid), base) != 0) {
                size_t n = strlen(base);
                if (n > 4 && lstrcmpiA(base + n - 4, ".exe") == 0)
                    km_set_name(e->pid, base);
            }
        }
    }
    name = km_name_of(e->pid);
    if (!km_wanted(e, name))
        return;
    ft.dwLowDateTime = e->time_lo;
    ft.dwHighDateTime = e->time_hi;
    nb_format_filetime(&ft, when);
    nb_wide_to_ansi((const WCHAR *)e->text, -1, text, sizeof text);
    switch (e->kind) {
    case NBK_EV_PROCESS_START:
        _snprintf(detail, sizeof detail, "parent %lu (%s)", e->ppid,
                  km_name_of(e->ppid) ? km_name_of(e->ppid) : "?");
        break;
    case NBK_EV_THREAD_START:
    case NBK_EV_THREAD_EXIT:
        _snprintf(detail, sizeof detail, "thread %lu", e->tid);
        break;
    case NBK_EV_LOST:
        _snprintf(detail, sizeof detail, "%lu events did not fit in the driver", e->pid);
        break;
    default:
        lstrcpynA(detail, text, sizeof detail);
        break;
    }
    detail[sizeof detail - 1] = '\0';
    sprintf(pid, "%lu", e->pid);
    if (km.csv) {
        nb_csv_field(when, FALSE);
        nb_csv_field(km_kind(e->kind), FALSE);
        nb_csv_field(pid, FALSE);
        nb_csv_field(name != NULL ? name : "", FALSE);
        nb_csv_field(detail, TRUE);
    } else {
        printf("%s %-14s %6s %-20s %s\n", when, km_kind(e->kind), pid, name != NULL ? name : "?",
               detail);
    }
}

/*
 * Converts the -e letters to NBK_FEATURE_* bits. Returns 0 if a letter
 * is not known.
 */
static unsigned long km_events(const char *text)
{
    unsigned long bits = 0;

    for (; *text != '\0'; text++) {
        switch (*text) {
        case 'p': bits |= NBK_FEATURE_PROCESS; break;
        case 't': bits |= NBK_FEATURE_THREAD; break;
        case 'i': bits |= NBK_FEATURE_IMAGE; break;
        case 'r': bits |= NBK_FEATURE_REGISTRY; break;
        default: return 0;
        }
    }
    return bits;
}

/*
 * Entry function of the "kmon" applet.
 */
int nb_applet_kmon(int argc, char **argv)
{
    unsigned long events = NBK_FEATURE_PROCESS | NBK_FEATURE_IMAGE | NBK_FEATURE_REGISTRY;
    unsigned long seconds = 0;
    struct nb_getopt go;
    struct nbk_monitor m;
    struct nbk_version v;
    struct nb_kdrv k;
    DWORD err, got, start;
    int c;

    memset(&km, 0, sizeof km);
    memset(&go, 0, sizeof go);
    while ((c = nb_getopt(argc, argv, "e:d:c", &go)) != -1) {
        if (c == 'e' && (events = km_events(go.arg)) != 0)
            ;
        else if (c == 'd' && nb_parse_ulong(go.arg, &seconds))
            ;
        else if (c == 'c')
            km.csv = TRUE;
        else {
            fprintf(stderr, "Usage: kmon [-e pitr] [-d seconds] [-c] [name | pid]\n");
            return 2;
        }
    }
    if (argc - go.index > 1) {
        fprintf(stderr, "Usage: kmon [-e pitr] [-d seconds] [-c] [name | pid]\n");
        return 2;
    }
    if (go.index < argc) {
        km.filter = argv[go.index];
        if (!nb_parse_ulong(km.filter, &km.filter_pid))
            km.filter_pid = 0;
    }
    memset(&k, 0, sizeof k);
    err = nb_kdrv_open(&k);
    if (err != NO_ERROR) {
        nb_kdrv_error("kmon", err);
        return 1;
    }
    km_snapshot();
    m.events = events;
    m.reserved = 0;
    err = nb_kdrv_ioctl(&k, IOCTL_NBK_MONITOR, &m, sizeof m, NULL, 0, NULL);
    if (err != NO_ERROR) {
        nb_win_error("kmon", "cannot start the event monitor", err);
        nb_kdrv_close(&k);
        return 1;
    }
    if (nb_kdrv_ioctl(&k, IOCTL_NBK_VERSION, NULL, 0, &v, sizeof v, &got) == NO_ERROR &&
        (v.reserved & events) != events)
        fprintf(stderr, "kmon: this Windows does not give all of the events that you asked for\n");
    if (km.csv)
        printf("\"Time\",\"Event\",\"PID\",\"Process\",\"Detail\"\n");
    SetConsoleCtrlHandler(km_ctrl, TRUE);
    start = GetTickCount();
    while (km.stop == 0 && (seconds == 0 || GetTickCount() - start < seconds * 1000UL)) {
        DWORD i, n;
        got = 0;
        if (nb_kdrv_ioctl(&k, IOCTL_NBK_READ_EVENTS, NULL, 0, km.events, sizeof km.events,
                          &got) != NO_ERROR)
            break;
        n = got / sizeof km.events[0];
        for (i = 0; i < n; i++)
            km_print(&km.events[i]);
        fflush(stdout);
        if (n < sizeof km.events / sizeof km.events[0])
            Sleep(100);
    }
    SetConsoleCtrlHandler(km_ctrl, FALSE);
    m.events = 0;
    nb_kdrv_ioctl(&k, IOCTL_NBK_MONITOR, &m, sizeof m, NULL, 0, NULL);
    nb_kdrv_close(&k);
    return 0;
}
