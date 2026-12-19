/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * events.cpp - The "events" applet. Shows the records of all event logs
 * together, in the order of their time.
 *
 * The functions are the same as those of FullEventLogView (classic
 * logs).
 *
 * Usage: events [-a | -d days | -h hours] [-n count] [-f types]
 *               [-l log,...] [-s source] [-t text] [-c]
 *   -a  Show all records. The default is the last 24 hours.
 *   -d  Show the records of the last "days" days.
 *   -h  Show the records of the last "hours" hours.
 *   -n  Show only the newest "count" records.
 *   -f  Show only these types: e (error), w (warning), i (information),
 *       s (audit success), f (audit failure).
 *   -l  Read only these logs. The default is all logs in
 *       HKLM\SYSTEM\CurrentControlSet\Services\EventLog.
 *   -s  Show only the records whose source contains this text.
 *   -t  Show only the records whose message contains this text.
 *   -c  Write CSV.
 *
 * Windows 9x has no event logs. The applet reads the classic logs. The
 * "Applications and Services" channels of Windows Vista and later are
 * not classic logs, except those that have a classic name.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbevt.h"
#include "../lib/nbutil.h"

#define EV_MAX_LOGS 64
#define EV_MSG_MAX 1024

/* One record that the applet keeps. */
struct ev_item {
    ULONGLONG time;
    const char *log;
    char source[64];
    WORD type;
    DWORD id;
    char *msg;
};

/* The settings and the records. */
static struct {
    ULONGLONG min_time;
    const char *types, *source, *text;
    unsigned long count;
    BOOL csv;
    struct ev_item *items;
    size_t nitems, cap;
    const char *log; /* The log that the walk reads now. */
    struct nb_evt_cache cache;
    char msg[16384];
} ev;

/*
 * Writes the usage text to standard error.
 */
static void ev_usage(void)
{
    fprintf(stderr, "Usage: events [-a | -d days | -h hours] [-n count] [-f ewisf]\n"
                    "              [-l log,...] [-s source] [-t text] [-c]\n");
}

/*
 * Walk function: keeps a record that passes the filters. Returns FALSE
 * if there is not sufficient memory.
 */
static BOOL ev_keep(void *ctx, const EVENTLOGRECORD *r)
{
    struct ev_item *it;
    char letter;
    size_t len;
    char *p;

    (void)ctx;
    nb_evt_type_name(r->EventType, &letter);
    if (ev.types != NULL && strchr(ev.types, letter) == NULL)
        return TRUE;
    if (ev.source != NULL && !nb_contains(nb_evt_source(r), ev.source))
        return TRUE;
    nb_evt_message(&ev.cache, ev.log, r, TRUE, ev.msg, sizeof ev.msg);
    if (ev.text != NULL && !nb_contains(ev.msg, ev.text))
        return TRUE;
    if (ev.nitems == ev.cap) {
        size_t cap = ev.cap ? ev.cap * 2 : 1024;
        struct ev_item *more = (struct ev_item *)nb_realloc(ev.items, cap * sizeof *more);
        if (more == NULL)
            return FALSE;
        ev.items = more;
        ev.cap = cap;
    }
    for (p = ev.msg; *p != '\0'; p++)
        if (*p == '\r' || *p == '\n' || *p == '\t')
            *p = ' ';
    len = strlen(ev.msg);
    if (len >= EV_MSG_MAX)
        len = EV_MSG_MAX - 1;
    it = &ev.items[ev.nitems];
    it->msg = (char *)nb_alloc(len + 1);
    if (it->msg == NULL)
        return FALSE;
    memcpy(it->msg, ev.msg, len);
    it->msg[len] = '\0';
    it->time = nb_evt_time(r);
    it->log = ev.log;
    lstrcpynA(it->source, nb_evt_source(r), sizeof it->source);
    it->type = r->EventType;
    it->id = r->EventID & 0xFFFF;
    ev.nitems++;
    return TRUE;
}

/*
 * Compares two records by time, for qsort.
 */
static int ev_compare(const void *a, const void *b)
{
    const struct ev_item *x = (const struct ev_item *)a, *y = (const struct ev_item *)b;
    return x->time < y->time ? -1 : x->time > y->time;
}

/*
 * Reads the names of the classic logs from the registry into names.
 * Each name is a copy that the caller releases. Returns the count.
 */
static int ev_log_names(char **names, int max)
{
    HKEY k;
    DWORD i;
    int n = 0;

    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, "SYSTEM\\CurrentControlSet\\Services\\EventLog", 0,
                      KEY_READ, &k) != ERROR_SUCCESS)
        return 0;
    for (i = 0; n < max; i++) {
        char name[256];
        DWORD len = sizeof name;
        if (RegEnumKeyExA(k, i, name, &len, NULL, NULL, NULL, NULL) != ERROR_SUCCESS)
            break;
        names[n] = (char *)nb_alloc(len + 1);
        if (names[n] != NULL)
            lstrcpyA(names[n++], name);
    }
    RegCloseKey(k);
    return n;
}

/*
 * Splits a comma-separated list of log names into names (copies).
 * Returns the count.
 */
static int ev_split_logs(const char *list, char **names, int max)
{
    int n = 0;

    while (*list != '\0' && n < max) {
        const char *end = strchr(list, ',');
        size_t len = end != NULL ? (size_t)(end - list) : strlen(list);
        if (len > 0 && (names[n] = (char *)nb_alloc(len + 1)) != NULL) {
            memcpy(names[n], list, len);
            names[n++][len] = '\0';
        }
        list += len;
        if (*list == ',')
            list++;
    }
    return n;
}

/*
 * Writes one record as text or CSV.
 */
static void ev_print(const struct ev_item *it)
{
    char when[32], id[16], letter;
    const char *type = nb_evt_type_name(it->type, &letter);
    FILETIME ft;

    ft.dwLowDateTime = (DWORD)it->time;
    ft.dwHighDateTime = (DWORD)(it->time >> 32);
    nb_format_filetime(&ft, when);
    sprintf(id, "%lu", (unsigned long)it->id);
    if (ev.csv) {
        nb_csv_field(when, FALSE);
        nb_csv_field(it->log, FALSE);
        nb_csv_field(type, FALSE);
        nb_csv_field(it->source, FALSE);
        nb_csv_field(id, FALSE);
        nb_csv_field(it->msg, TRUE);
    } else {
        printf("%s %-11s %-13s %-24s %5s %s\n", when, it->log, type, it->source, id, it->msg);
    }
}

/*
 * Entry function of the "events" applet.
 */
int nb_applet_events(int argc, char **argv)
{
    char *logs[EV_MAX_LOGS];
    const char *log_list = NULL;
    struct nb_getopt go;
    unsigned long v;
    BOOL all = FALSE;
    size_t i, first;
    int nlogs, c, l, read_ok = 0;

    memset(&ev, 0, sizeof ev);
    memset(&go, 0, sizeof go);
    ev.min_time = nb_now() - 24ULL * 3600ULL * 10000000ULL;
    while ((c = nb_getopt(argc, argv, "ad:h:n:f:l:s:t:c", &go)) != -1) {
        switch (c) {
        case 'a': all = TRUE; break;
        case 'c': ev.csv = TRUE; break;
        case 'f': ev.types = go.arg; break;
        case 'l': log_list = go.arg; break;
        case 's': ev.source = go.arg; break;
        case 't': ev.text = go.arg; break;
        case 'd':
        case 'h':
            if (!nb_parse_ulong(go.arg, &v) || v == 0) {
                ev_usage();
                return 2;
            }
            ev.min_time = nb_now() - (ULONGLONG)v * (c == 'd' ? 24ULL : 1ULL) * 3600ULL *
                                         10000000ULL;
            break;
        case 'n':
            if (!nb_parse_ulong(go.arg, &ev.count)) {
                ev_usage();
                return 2;
            }
            break;
        default:
            ev_usage();
            return 2;
        }
    }
    if (go.index < argc) {
        ev_usage();
        return 2;
    }
    if (all)
        ev.min_time = 0;
    if (!nb_evt_available()) {
        fprintf(stderr, "events: this Windows does not have event logs\n");
        return 1;
    }
    nlogs = log_list != NULL ? ev_split_logs(log_list, logs, EV_MAX_LOGS)
                             : ev_log_names(logs, EV_MAX_LOGS);
    for (l = 0; l < nlogs; l++) {
        DWORD err;
        ev.log = logs[l];
        err = nb_evt_walk(NULL, logs[l], FALSE, ev.min_time, ev_keep, NULL);
        if (err == ERROR_SUCCESS)
            read_ok++;
        else if (log_list != NULL)
            nb_win_error("events", logs[l], err);
    }
    nb_evt_cache_clear(&ev.cache);
    if (read_ok == 0 && nlogs > 0 && log_list != NULL)
        return 1;
    qsort(ev.items, ev.nitems, sizeof *ev.items, ev_compare);
    first = ev.count != 0 && ev.nitems > ev.count ? ev.nitems - ev.count : 0;
    if (ev.csv)
        printf("\"Time\",\"Log\",\"Type\",\"Source\",\"Event ID\",\"Message\"\n");
    for (i = first; i < ev.nitems; i++)
        ev_print(&ev.items[i]);
    if (!ev.csv)
        fprintf(stderr, "events: %lu records from %d logs\n", (unsigned long)(ev.nitems - first),
                read_ok);
    for (i = 0; i < ev.nitems; i++)
        nb_free(ev.items[i].msg);
    nb_free(ev.items);
    for (l = 0; l < nlogs; l++)
        nb_free(logs[l]);
    return 0;
}
