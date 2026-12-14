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
#include "../lib/nbutil.h"

typedef HANDLE(WINAPI *to_open_fn)(const char *, const char *);
typedef BOOL(WINAPI *to_read_fn)(HANDLE, DWORD, DWORD, void *, DWORD, DWORD *, DWORD *);
typedef BOOL(WINAPI *to_close_fn)(HANDLE);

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
 * Returns the source name of an event record. The name follows the
 * fixed part of the record.
 */
static const char *to_source(const EVENTLOGRECORD *r)
{
    return (const char *)(r + 1);
}

/*
 * Returns string number index of an event record, or "" if the record
 * has fewer strings.
 */
static const char *to_string(const EVENTLOGRECORD *r, int index)
{
    const char *s = (const char *)r + r->StringOffset;
    int i;

    if (index >= r->NumStrings)
        return "";
    for (i = 0; i < index; i++)
        s += strlen(s) + 1;
    return s;
}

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
    const char *src = to_source(r);

    if (id == 1074 && lstrcmpiA(src, "USER32") == 0) {
        /* Strings: process, computer, reason, code, type, comment, user. */
        snprintf(st->pending_by, sizeof st->pending_by, "%s (%s)", to_string(r, 0),
                 to_string(r, 6));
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
 * Writes a CSV field: in quotes, with each quote doubled.
 */
static void to_csv(const char *text, BOOL last)
{
    putchar('"');
    for (; *text != '\0'; text++) {
        if (*text == '"')
            putchar('"');
        putchar(*text);
    }
    putchar('"');
    putchar(last ? '\n' : ',');
}

/*
 * Entry function of the "turnedon" applet.
 */
int nb_applet_turnedon(int argc, char **argv)
{
    to_open_fn open_log = (to_open_fn)(void *)nb_proc("advapi32.dll", "OpenEventLogA");
    to_read_fn read_log = (to_read_fn)(void *)nb_proc("advapi32.dll", "ReadEventLogA");
    to_close_fn close_log = (to_close_fn)(void *)nb_proc("advapi32.dll", "CloseEventLog");
    struct to_state st;
    struct nb_getopt go;
    unsigned long limit = 0;
    BOOL csv = FALSE;
    DWORD size = 64 * 1024, got, need, i, first;
    BYTE *buf;
    HANDLE log;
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
    if (open_log == NULL || read_log == NULL || close_log == NULL || nb_is_win9x()) {
        fprintf(stderr, "turnedon: this version of Windows has no event log\n");
        return 1;
    }
    log = open_log(NULL, "System");
    if (log == NULL) {
        nb_win_error("turnedon", "cannot open the System event log", GetLastError());
        return 1;
    }
    memset(&st, 0, sizeof st);
    buf = (BYTE *)nb_alloc(size);
    while (buf != NULL) {
        BYTE *p;
        if (!read_log(log, EVENTLOG_SEQUENTIAL_READ | EVENTLOG_FORWARDS_READ, 0, buf, size, &got,
                      &need)) {
            if (GetLastError() == ERROR_INSUFFICIENT_BUFFER && need > size) {
                BYTE *more = (BYTE *)nb_realloc(buf, need);
                if (more == NULL)
                    break;
                buf = more;
                size = need;
                continue;
            }
            break;
        }
        for (p = buf; p < buf + got && ((EVENTLOGRECORD *)p)->Length > 0;
             p += ((EVENTLOGRECORD *)p)->Length)
            to_record(&st, (const EVENTLOGRECORD *)p);
    }
    nb_free(buf);
    close_log(log);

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
            to_csv(on, FALSE);
            to_csv(off, FALSE);
            to_csv(span, FALSE);
            to_csv(type, FALSE);
            to_csv(p->by, TRUE);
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
