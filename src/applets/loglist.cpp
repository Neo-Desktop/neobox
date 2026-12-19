/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * loglist.cpp - The "loglist" applet. Shows event log records.
 *
 * The functions are the same as those of PsLogList.
 *
 * Usage: loglist [-n count] [-d days] [-h hours] [-m minutes] [-r] [-s]
 *                [-t delimiter] [-i ids] [-e ids] [-f types]
 *                [\\computer] [log]
 *   -n  Show only the newest "count" records.
 *   -d  Show only records of the last "days" days.
 *   -h  Show only records of the last "hours" hours.
 *   -m  Show only records of the last "minutes" minutes.
 *   -r  Show the oldest records first.
 *   -s  Show one line for each record, with delimiters.
 *   -t  The delimiter for -s. The default is a comma.
 *   -i  Show only these event IDs, for example 7036,7040.
 *   -e  Do not show these event IDs.
 *   -f  Show only these types: e (error), w (warning), i (information),
 *       s (audit success), f (audit failure). For example -f ew.
 * The default log is "System". Windows 9x does not have event logs.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbevt.h"
#include "../lib/nbsec.h"
#include "../lib/nbutil.h"

/* Options of the applet. */
struct ll_opts {
    unsigned long count;  /* -n, 0 = all */
    ULONGLONG min_time;   /* Oldest time to show, in 100 ns; 0 = all. */
    BOOL reverse;         /* -r */
    BOOL single;          /* -s */
    const char *delim;    /* -t */
    const char *include;  /* -i */
    const char *exclude;  /* -e */
    const char *types;    /* -f */
    const char *machine;  /* \\computer */
    const char *log;      /* Log name. */
};

/*
 * Writes the usage text to standard error.
 */
static void ll_usage(void)
{
    fprintf(stderr,
            "Usage: loglist [-n count] [-d days] [-h hours] [-m minutes] [-r] [-s]\n"
            "               [-t delimiter] [-i ids] [-e ids] [-f ewisf]\n"
            "               [\\\\computer] [log]\n");
}

/*
 * Returns TRUE if id is in the comma-separated list.
 */
static BOOL ll_in_list(const char *list, DWORD id)
{
    while (list != NULL && *list != '\0') {
        unsigned long v = 0;
        BOOL digits = FALSE;
        while (*list >= '0' && *list <= '9') {
            v = v * 10UL + (unsigned long)(*list++ - '0');
            digits = TRUE;
        }
        if (digits && v == id)
            return TRUE;
        while (*list != '\0' && (*list < '0' || *list > '9'))
            list++;
    }
    return FALSE;
}

/*
 * Returns TRUE if a record passes the ID and type filters.
 */
static BOOL ll_match(const struct ll_opts *o, const EVENTLOGRECORD *r)
{
    DWORD id = r->EventID & 0xFFFF;
    char letter;

    nb_evt_type_name(r->EventType, &letter);
    if (o->include != NULL && !ll_in_list(o->include, id))
        return FALSE;
    if (o->exclude != NULL && ll_in_list(o->exclude, id))
        return FALSE;
    if (o->types != NULL && strchr(o->types, letter) == NULL)
        return FALSE;
    return TRUE;
}

/*
 * Writes one record.
 */
static void ll_print(struct nb_evt_cache *c, const struct ll_opts *o, const EVENTLOGRECORD *r)
{
    const char *source = (const char *)(r + 1);
    const char *computer = source + strlen(source) + 1;
    DWORD id = r->EventID & 0xFFFF;
    ULONGLONG t = nb_evt_time(r);
    char letter, when[32], user[512], msg[16384];
    const char *type = nb_evt_type_name(r->EventType, &letter);
    FILETIME ft;

    ft.dwLowDateTime = (DWORD)t;
    ft.dwHighDateTime = (DWORD)(t >> 32);
    nb_format_filetime(&ft, when);
    lstrcpyA(user, "N/A");
    if (r->UserSidLength > 0)
        nb_sid_to_name(o->machine, (PSID)((const BYTE *)r + r->UserSidOffset), user,
                       sizeof user);
    nb_evt_message(c, o->log, r, o->machine == NULL, msg, sizeof msg);

    if (o->single) {
        char *p;
        for (p = msg; *p != '\0'; p++)
            if (*p == '\r' || *p == '\n' || *p == '\t')
                *p = ' ';
        printf("%lu%s%s%s%s%s%s%s%s%s%s%s%lu%s%s%s%s\n", (unsigned long)r->RecordNumber,
               o->delim, o->log, o->delim, source, o->delim, type, o->delim, computer,
               o->delim, when, o->delim, (unsigned long)id, o->delim, user, o->delim, msg);
    } else {
        printf("[%lu] %s\n", (unsigned long)r->RecordNumber, source);
        printf("   Type:     %s\n", type);
        printf("   Computer: %s\n", computer);
        printf("   Time:     %s   ID: %lu\n", when, (unsigned long)id);
        printf("   User:     %s\n", user);
        printf("%s\n\n", msg);
    }
}

/*
 * Reads the options into o. Returns FALSE if they are not correct.
 */
static BOOL ll_options(int argc, char **argv, struct ll_opts *o)
{
    struct nb_getopt g;
    unsigned long v;
    ULONGLONG span = 0;
    int c;

    memset(&g, 0, sizeof g);
    memset(o, 0, sizeof *o);
    o->delim = ",";
    o->log = "System";
    while ((c = nb_getopt(argc, argv, "n:d:h:m:rst:i:e:f:?", &g)) != -1) {
        switch (c) {
        case 'n':
            if (!nb_parse_ulong(g.arg, &o->count))
                return FALSE;
            break;
        case 'd': case 'h': case 'm':
            if (!nb_parse_ulong(g.arg, &v))
                return FALSE;
            span = (ULONGLONG)v * 600000000ULL * (c == 'd' ? 1440ULL : c == 'h' ? 60ULL : 1ULL);
            break;
        case 'r': o->reverse = TRUE; break;
        case 's': o->single = TRUE; break;
        case 't': o->delim = g.arg; break;
        case 'i': o->include = g.arg; break;
        case 'e': o->exclude = g.arg; break;
        case 'f': o->types = g.arg; break;
        default: return FALSE;
        }
    }
    if (span != 0)
        o->min_time = nb_now() - span;
    for (; g.index < argc; g.index++) {
        if (argv[g.index][0] == '\\' && argv[g.index][1] == '\\')
            o->machine = argv[g.index];
        else
            o->log = argv[g.index];
    }
    return TRUE;
}

/* State of a walk that prints records. */
struct ll_print_ctx {
    struct nb_evt_cache cache;
    const struct ll_opts *o;
    unsigned long shown;   /* Number of records shown. */
    unsigned long limit;   /* Stop after this number; 0 = no limit. */
    DWORD first;           /* Lowest record number to show (for -r -n). */
    BOOL found;            /* Set when the count walk found the limit. */
};

/*
 * Walk function: prints a record. Returns FALSE at the limit.
 */
static BOOL ll_print_fn(void *ctx, const EVENTLOGRECORD *r)
{
    struct ll_print_ctx *pc = (struct ll_print_ctx *)ctx;

    if (r->RecordNumber < pc->first || !ll_match(pc->o, r))
        return TRUE;
    ll_print(&pc->cache, pc->o, r);
    pc->shown++;
    return pc->limit == 0 || pc->shown < pc->limit;
}

/*
 * Walk function: counts records from the newest, and keeps the record
 * number of the record at the limit. Returns FALSE at the limit.
 */
static BOOL ll_count_fn(void *ctx, const EVENTLOGRECORD *r)
{
    struct ll_print_ctx *pc = (struct ll_print_ctx *)ctx;

    if (!ll_match(pc->o, r))
        return TRUE;
    pc->shown++;
    if (pc->shown >= pc->limit) {
        pc->first = r->RecordNumber;
        pc->found = TRUE;
        return FALSE;
    }
    return TRUE;
}

/*
 * Entry function of the "loglist" applet.
 */
int nb_applet_loglist(int argc, char **argv)
{
    struct ll_opts o;
    struct ll_print_ctx pc;
    DWORD err;

    if (!ll_options(argc, argv, &o)) {
        ll_usage();
        return 1;
    }
    if (!nb_evt_available()) {
        fprintf(stderr, "loglist: this Windows does not have event logs\n");
        return 1;
    }
    memset(&pc, 0, sizeof pc);
    pc.o = &o;
    pc.limit = o.count;

    if (o.reverse && o.count > 0) {
        /* Find the oldest of the newest "count" records, then show from
         * it forwards. */
        err = nb_evt_walk(o.machine, o.log, FALSE, o.min_time, ll_count_fn, &pc);
        if (err != ERROR_SUCCESS) {
            nb_win_error("loglist", "cannot read the event log", err);
            return 1;
        }
        pc.shown = 0;
        if (!pc.found)
            pc.first = 0;
    }
    err = nb_evt_walk(o.machine, o.log, o.reverse, o.min_time, ll_print_fn, &pc);
    nb_evt_cache_clear(&pc.cache);
    if (err != ERROR_SUCCESS) {
        nb_win_error("loglist", "cannot read the event log", err);
        return 1;
    }
    return 0;
}
