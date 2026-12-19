/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * activity.cpp - The "activity" applet. Shows what occurred on the
 * computer, from many traces that Windows keeps, in the order of time.
 *
 * The functions are the same as those of LastActivityView.
 *
 * Usage: activity [-a | -d days] [-n count] [-c]
 *   -a  Show all events. The default is the last 7 days.
 *   -d  Show the events of the last "days" days.
 *   -n  Show only the newest "count" events.
 *   -c  Write CSV.
 *
 * The sources are:
 *   System log       Start, shut down, unexpected shut down, restart
 *                    request, sleep, resume and new services.
 *   Application log  Software installed or removed (Windows Installer)
 *                    and program crashes.
 *   Security log     Workstation locked and unlocked (as administrator).
 *   Recent folder    Files that the user opened.
 *   Prefetch folder  Programs that ran (as administrator, XP and later).
 *
 * The "executed" applet shows more data about the programs that ran.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbevt.h"
#include "../lib/nblnk.h"
#include "../lib/nbutil.h"

/* One event of the list. */
struct ac_item {
    ULONGLONG time;
    const char *action;
    char what[MAX_PATH + 64];
    const char *source;
};

/* An event log record that the applet knows: log, source, ID, action. */
struct ac_rule {
    const char *log;
    const char *source; /* NULL: any source. */
    DWORD id;
    const char *action;
    int string; /* Insertion string for the description, or -1. */
};

/* The event log records that the applet shows. */
static const struct ac_rule ac_rules[] = {
    {"System", "EventLog", 6005, "System started", -1},
    {"System", "EventLog", 6006, "System shut down", -1},
    {"System", "EventLog", 6008, "Unexpected shut down", -1},
    {"System", "User32", 1074, "Restart or shut down requested", 0},
    {"System", "Microsoft-Windows-Kernel-Power", 42, "Sleep", -1},
    {"System", "Microsoft-Windows-Power-Troubleshooter", 1, "Resume from sleep", -1},
    {"System", "Service Control Manager", 7045, "Service installed", 0},
    {"Application", "MsiInstaller", 11707, "Software installed", 0},
    {"Application", "MsiInstaller", 11724, "Software removed", 0},
    {"Application", "Application Error", 1000, "Program crashed", 0},
    {"Security", NULL, 4800, "Workstation locked", -1},
    {"Security", NULL, 4801, "Workstation unlocked", -1},
};

/* The settings and the events. */
static struct {
    ULONGLONG min_time;
    struct ac_item *items;
    size_t count, cap;
    const char *log; /* The log that the walk reads now. */
} ac;

/*
 * Adds an event. Returns FALSE if there is not sufficient memory.
 */
static BOOL ac_add(ULONGLONG t, const char *action, const char *what, const char *source)
{
    struct ac_item *it;

    if (ac.min_time != 0 && t < ac.min_time)
        return TRUE;
    if (ac.count == ac.cap) {
        size_t cap = ac.cap ? ac.cap * 2 : 256;
        struct ac_item *more = (struct ac_item *)nb_realloc(ac.items, cap * sizeof *more);
        if (more == NULL)
            return FALSE;
        ac.items = more;
        ac.cap = cap;
    }
    it = &ac.items[ac.count++];
    it->time = t;
    it->action = action;
    it->source = source;
    lstrcpynA(it->what, what, sizeof it->what);
    return TRUE;
}

/*
 * Walk function: adds a record if a rule knows it.
 */
static BOOL ac_record(void *ctx, const EVENTLOGRECORD *r)
{
    DWORD id = r->EventID & 0xFFFF;
    size_t i;

    (void)ctx;
    for (i = 0; i < sizeof ac_rules / sizeof ac_rules[0]; i++) {
        const struct ac_rule *u = &ac_rules[i];
        if (u->id != id || lstrcmpiA(u->log, ac.log) != 0)
            continue;
        if (u->source != NULL && lstrcmpiA(u->source, nb_evt_source(r)) != 0)
            continue;
        return ac_add(nb_evt_time(r), u->action, u->string >= 0 ? nb_evt_string(r, u->string) : "",
                      ac.log);
    }
    return TRUE;
}

/*
 * Converts a FILETIME to 100 ns units.
 */
static ULONGLONG ac_ft(const FILETIME *ft)
{
    return ((ULONGLONG)ft->dwHighDateTime << 32) | ft->dwLowDateTime;
}

/*
 * Adds the files of the Recent folder and the programs in the Prefetch
 * folder. The time of a shortcut is the time of the last open.
 */
static void ac_folders(void)
{
    typedef BOOL(WINAPI * folder_fn)(HWND, LPSTR, int, BOOL);
    folder_fn folder = (folder_fn)(void *)nb_proc("shell32.dll", "SHGetSpecialFolderPathA");
    char dir[MAX_PATH], pattern[MAX_PATH + 16];
    WIN32_FIND_DATAA fd;
    HANDLE h;

    if (folder != NULL && folder(NULL, dir, 0x0008 /* CSIDL_RECENT */, FALSE)) {
        _snprintf(pattern, sizeof pattern, "%s\\*.lnk", dir);
        pattern[sizeof pattern - 1] = '\0';
        h = FindFirstFileA(pattern, &fd);
        if (h != INVALID_HANDLE_VALUE) {
            do {
                char path[MAX_PATH * 2];
                struct nb_lnk k;
                const char *what = fd.cFileName;
                _snprintf(path, sizeof path, "%s\\%s", dir, fd.cFileName);
                path[sizeof path - 1] = '\0';
                if (nb_lnk_read_file(path, &k) && k.target[0] != '\0')
                    what = k.target;
                ac_add(ac_ft(&fd.ftLastWriteTime), "File opened", what, "Recent");
            } while (FindNextFileA(h, &fd));
            FindClose(h);
        }
    }
    if (GetWindowsDirectoryA(dir, sizeof dir) == 0)
        return;
    _snprintf(pattern, sizeof pattern, "%s\\Prefetch\\*.pf", dir);
    pattern[sizeof pattern - 1] = '\0';
    h = FindFirstFileA(pattern, &fd);
    if (h == INVALID_HANDLE_VALUE)
        return;
    do {
        char *dash = strrchr(fd.cFileName, '-');
        if (dash != NULL)
            *dash = '\0';
        ac_add(ac_ft(&fd.ftLastWriteTime), "Program ran", fd.cFileName, "Prefetch");
    } while (FindNextFileA(h, &fd));
    FindClose(h);
}

/*
 * Compares two events by time, for qsort.
 */
static int ac_compare(const void *a, const void *b)
{
    const struct ac_item *x = (const struct ac_item *)a, *y = (const struct ac_item *)b;
    return x->time < y->time ? -1 : x->time > y->time;
}

/*
 * Entry function of the "activity" applet.
 */
int nb_applet_activity(int argc, char **argv)
{
    static const char *logs[] = {"System", "Application", "Security"};
    struct nb_getopt go;
    unsigned long days = 7, limit = 0;
    BOOL csv = FALSE;
    size_t i, first;
    int c;

    memset(&ac, 0, sizeof ac);
    memset(&go, 0, sizeof go);
    while ((c = nb_getopt(argc, argv, "ad:n:c", &go)) != -1) {
        if (c == 'a')
            days = 0;
        else if (c == 'c')
            csv = TRUE;
        else if (c == 'd' && nb_parse_ulong(go.arg, &days) && days > 0)
            ;
        else if (c == 'n' && nb_parse_ulong(go.arg, &limit))
            ;
        else {
            fprintf(stderr, "Usage: activity [-a | -d days] [-n count] [-c]\n");
            return 2;
        }
    }
    if (go.index < argc) {
        fprintf(stderr, "Usage: activity [-a | -d days] [-n count] [-c]\n");
        return 2;
    }
    if (days != 0)
        ac.min_time = nb_now() - (ULONGLONG)days * 24ULL * 3600ULL * 10000000ULL;
    if (nb_evt_available()) {
        for (i = 0; i < sizeof logs / sizeof logs[0]; i++) {
            ac.log = logs[i];
            /* The Security log needs an administrator: ignore its error. */
            nb_evt_walk(NULL, logs[i], FALSE, ac.min_time, ac_record, NULL);
        }
    }
    ac_folders();
    qsort(ac.items, ac.count, sizeof *ac.items, ac_compare);
    first = limit != 0 && ac.count > limit ? ac.count - limit : 0;
    if (csv)
        printf("\"Time\",\"Action\",\"Description\",\"Source\"\n");
    for (i = first; i < ac.count; i++) {
        const struct ac_item *it = &ac.items[i];
        char when[32];
        FILETIME ft;
        ft.dwLowDateTime = (DWORD)it->time;
        ft.dwHighDateTime = (DWORD)(it->time >> 32);
        nb_format_filetime(&ft, when);
        if (csv) {
            nb_csv_field(when, FALSE);
            nb_csv_field(it->action, FALSE);
            nb_csv_field(it->what, FALSE);
            nb_csv_field(it->source, TRUE);
        } else {
            printf("%s  %-30s %s\n", when, it->action, it->what);
        }
    }
    nb_free(ac.items);
    return 0;
}
