/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * turnedon.cpp - The "turnedon" applet. Shows when the computer was
 * started and shut down.
 *
 * The functions are the same as those of TurnedOnTimesView.
 *
 * Usage: turnedon [-n count] [-c]
 *   -n  Show only the newest "count" periods.
 *   -c  Write CSV.
 *
 * The data comes from the System event log. Event 6005 of the
 * EventLog service marks a start. Event 6006 marks a normal shut down.
 * Event 6008 marks an unexpected shut down. Event 1074 gives the
 * program and the user that started a shut down. Windows 9x has no
 * event log.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbevt.h"
#include "../lib/nbutil.h"

/* One period from a start to a shut down. */
struct to_period {
    DWORD start;        /* Start time, in seconds since 1970 (UTC). */
    DWORD stop;         /* Shut-down time, or 0 if not known. */
    char type[16];      /* "Normal", "Unexpected" or "" (still on). */
    char by[160];       /* Program and user of event 1074. */
};

/* The state of one read of the log. */
struct to_state {
    struct to_period *list;
    DWORD count, cap;
    BOOL open;          /* TRUE if the last period has no shut down yet. */
    char pending_by[160];
};

/*
 * Adds a new period that starts at the time start. Returns FALSE if
 * there is not sufficient memory.
 */
static BOOL to_add(struct to_state *st, DWORD start)
{
    if (st->count == st->cap) {
        DWORD cap = st->cap == 0 ? 64 : st->cap * 2;
        struct to_period *more =
            (struct to_period *)nb_realloc(st->list, cap * sizeof *st->list);
        if (more == NULL)
            return FALSE;
        st->list = more;
        st->cap = cap;
    }
    memset(&st->list[st->count], 0, sizeof st->list[0]);
    st->list[st->count].start = start;
    st->count++;
    st->open = TRUE;
    return TRUE;
}

/*
 * Uses one event record (oldest records first). Changes the periods
 * for the start and shut-down events.
 */
static void to_record(struct to_state *st, const EVENTLOGRECORD *r)
{
    DWORD id = r->EventID & 0xFFFF;
    const char *src = nb_evt_source(r);

    if (id == 1074 && lstrcmpiA(src, "USER32") == 0) {
        /* Strings: process, computer, reason, code, type, comment, user. */
        snprintf(st->pending_by, sizeof st->pending_by, "%s (%s)", nb_evt_string(r, 0),
                 nb_evt_string(r, 6));
        return;
    }
    if (lstrcmpiA(src, "EventLog") != 0)
        return;
    if (id == 6005) {
        if (st->open && st->count > 0) {
            /* A start without a shut down before it. */
            lstrcpyA(st->list[st->count - 1].type, "Unexpected");
        }
        st->pending_by[0] = '\0';
        to_add(st, r->TimeGenerated);
    } else if ((id == 6006 || id == 6008) && st->open && st->count > 0) {
        struct to_period *p = &st->list[st->count - 1];
        /* For 6008, Windows writes the event at the next start. The
         * shut-down time is not exact, thus the time stays unknown. */
        if (id == 6006) {
            p->stop = r->TimeGenerated;
            lstrcpyA(p->type, "Normal");
            lstrcpynA(p->by, st->pending_by, sizeof p->by);
        } else {
            lstrcpyA(p->type, "Unexpected");
        }
        st->pending_by[0] = '\0';
        st->open = FALSE;
    }
}

/*
 * Writes a time in seconds since 1970 (UTC) as local time into buf.
 * Writes "" for 0.
 */
static void to_time(DWORD secs, char *buf)
{
    ULONGLONG t;
    FILETIME ft;

    buf[0] = '\0';
    if (secs == 0)
        return;
    t = (ULONGLONG)secs * 10000000ULL + 116444736000000000ULL;
    ft.dwLowDateTime = (DWORD)t;
    ft.dwHighDateTime = (DWORD)(t >> 32);
    nb_format_filetime(&ft, buf);
}

/*
 * Walk function: adds one record to the periods. Called by nb_evt_walk.
 */
static BOOL to_walk(void *ctx, const EVENTLOGRECORD *r)
{
    to_record((struct to_state *)ctx, r);
    return TRUE;
}

/*
 * Entry function of the "turnedon" applet.
 */
int nb_applet_turnedon(int argc, char **argv)
{
    struct to_state st;
    struct nb_getopt go;
    unsigned long limit = 0;
    BOOL csv = FALSE;
    DWORD err, i, first;
    int c;

    memset(&go, 0, sizeof go);
    while ((c = nb_getopt(argc, argv, "n:c", &go)) != -1) {
        if (c == 'c') {
            csv = TRUE;
        } else if (c != 'n' || !nb_parse_ulong(go.arg, &limit)) {
            fprintf(stderr, "Usage: turnedon [-n count] [-c]\n"
                            "  -n  Show only the newest \"count\" periods.\n"
                            "  -c  Write CSV.\n");
            return 2;
        }
    }
    if (go.index < argc) {
        fprintf(stderr, "Usage: turnedon [-n count] [-c]\n");
        return 2;
    }
    if (!nb_evt_available()) {
        fprintf(stderr, "turnedon: this version of Windows has no event log\n");
        return 1;
    }
    memset(&st, 0, sizeof st);
    err = nb_evt_walk(NULL, "System", TRUE, 0, to_walk, &st);
    if (err != ERROR_SUCCESS) {
        nb_win_error("turnedon", "cannot read the System event log", err);
        nb_free(st.list);
        return 1;
    }

    first = limit != 0 && st.count > limit ? st.count - (DWORD)limit : 0;
    if (csv)
        printf("\"Startup time\",\"Shutdown time\",\"Duration\",\"Shutdown type\","
               "\"Shutdown by\"\n");
    else
        printf("%-20s %-20s %-14s %-11s %s\n", "Startup time", "Shutdown time", "Duration",
               "Type", "Shutdown by");
    for (i = first; i < st.count; i++) {
        const struct to_period *p = &st.list[i];
        char on[32], off[32], span[32] = "";
        const char *type = p->type;
        to_time(p->start, on);
        to_time(p->stop, off);
        if (p->stop >= p->start && p->stop != 0)
            nb_format_span((ULONGLONG)(p->stop - p->start) * 10000000ULL, span);
        if (type[0] == '\0' && i == st.count - 1)
            type = "Still on";
        if (csv) {
            nb_csv_field(on, FALSE);
            nb_csv_field(off, FALSE);
            nb_csv_field(span, FALSE);
            nb_csv_field(type, FALSE);
            nb_csv_field(p->by, TRUE);
        } else {
            printf("%-20s %-20s %-14s %-11s %s\n", on, off[0] != '\0' ? off : "-", span, type,
                   p->by);
        }
    }
    if (!csv)
        printf("\n%lu periods\n", (unsigned long)(st.count - first));
    nb_free(st.list);
    return 0;
}
