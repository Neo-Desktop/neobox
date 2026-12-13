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
#include "../lib/nbsec.h"
#include "../lib/nbutil.h"

#define LL_MAX_MODULES 8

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

/* The message files of the last event source. */
struct ll_cache {
    char source[256];
    HMODULE modules[LL_MAX_MODULES];
    int count;
};

typedef HANDLE(WINAPI *open_log_fn)(LPCSTR, LPCSTR);
typedef BOOL(WINAPI *read_log_fn)(HANDLE, DWORD, DWORD, LPVOID, DWORD, DWORD *, DWORD *);
typedef BOOL(WINAPI *close_log_fn)(HANDLE);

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
 * Returns the type name of an event, and its filter letter in *letter.
 */
static const char *ll_type_name(WORD type, char *letter)
{
    switch (type) {
    case EVENTLOG_ERROR_TYPE: *letter = 'e'; return "ERROR";
    case EVENTLOG_WARNING_TYPE: *letter = 'w'; return "WARNING";
    case EVENTLOG_AUDIT_SUCCESS: *letter = 's'; return "AUDIT SUCCESS";
    case EVENTLOG_AUDIT_FAILURE: *letter = 'f'; return "AUDIT FAILURE";
    default: *letter = 'i'; return "INFORMATION";
    }
}

/*
 * Releases the message files in the cache.
 */
static void ll_cache_clear(struct ll_cache *c)
{
    int i;

    for (i = 0; i < c->count; i++)
        FreeLibrary(c->modules[i]);
    c->count = 0;
    c->source[0] = '\0';
}

/*
 * Loads the message files of an event source into the cache. The
 * registry key Services\EventLog\<log>\<source> names the files.
 */
static void ll_cache_load(struct ll_cache *c, const char *log, const char *source)
{
    char key[512], files[2048];
    char *p, *next;

    if (_stricmp(c->source, source) == 0)
        return;
    ll_cache_clear(c);
    lstrcpynA(c->source, source, sizeof c->source);
    _snprintf(key, sizeof key, "SYSTEM\\CurrentControlSet\\Services\\EventLog\\%s\\%s", log,
              source);
    key[sizeof key - 1] = '\0';
    if (!nb_reg_string(HKEY_LOCAL_MACHINE, key, "EventMessageFile", files, sizeof files, 0))
        return;
    for (p = files; p != NULL && *p != '\0' && c->count < LL_MAX_MODULES; p = next) {
        HMODULE h;
        next = strchr(p, ';');
        if (next != NULL)
            *next++ = '\0';
        h = LoadLibraryExA(p, NULL, LOAD_LIBRARY_AS_DATAFILE);
        if (h != NULL)
            c->modules[c->count++] = h;
    }
}

/*
 * Appends text to out. Stops at the end of out (size bytes).
 */
static void ll_append(char *out, size_t size, size_t *len, const char *text, size_t n)
{
    if (*len + 1 >= size)
        return;
    if (n > size - *len - 1)
        n = size - *len - 1;
    memcpy(out + *len, text, n);
    *len += n;
    out[*len] = '\0';
}

/*
 * Puts the insertion strings into a message text. "%1" becomes the
 * first string, and so on. The function removes a format part such as
 * "!s!".
 */
static void ll_substitute(const char *fmt, char **strings, WORD nstrings, char *out,
                          size_t size)
{
    size_t len = 0;

    out[0] = '\0';
    while (*fmt != '\0') {
        if (fmt[0] == '%' && fmt[1] >= '1' && fmt[1] <= '9') {
            unsigned long n = 0;
            fmt++;
            while (*fmt >= '0' && *fmt <= '9')
                n = n * 10UL + (unsigned long)(*fmt++ - '0');
            if (*fmt == '!') {
                const char *e = strchr(fmt + 1, '!');
                if (e != NULL)
                    fmt = e + 1;
            }
            if (n >= 1 && n <= nstrings)
                ll_append(out, size, &len, strings[n - 1], strlen(strings[n - 1]));
        } else if (fmt[0] == '%' && (fmt[1] == 'n' || fmt[1] == 'r')) {
            ll_append(out, size, &len, "\n", 1);
            fmt += 2;
        } else if (fmt[0] == '%' && fmt[1] == 't') {
            ll_append(out, size, &len, "\t", 1);
            fmt += 2;
        } else if (fmt[0] == '%' && fmt[1] != '\0' && fmt[1] != '%') {
            ll_append(out, size, &len, fmt + 1, 1);
            fmt += 2;
        } else {
            ll_append(out, size, &len, fmt, 1);
            fmt++;
        }
    }
}

/*
 * Makes the message text of a record into out. If no message file has
 * the event, the text is the list of insertion strings.
 */
static void ll_message(struct ll_cache *c, const struct ll_opts *o, const EVENTLOGRECORD *r,
                       const char *source, char *out, size_t size)
{
    char *strings[64];
    char fmt[8192];
    WORD n = r->NumStrings < 64 ? r->NumStrings : 64;
    const char *s = (const char *)r + r->StringOffset;
    WORD i;
    int m;

    for (i = 0; i < n; i++) {
        strings[i] = (char *)s;
        s += strlen(s) + 1;
    }
    if (o->machine == NULL) {
        ll_cache_load(c, o->log, source);
        for (m = 0; m < c->count; m++) {
            if (FormatMessageA(FORMAT_MESSAGE_FROM_HMODULE | FORMAT_MESSAGE_IGNORE_INSERTS,
                               c->modules[m], r->EventID, 0, fmt, sizeof fmt, NULL) > 0) {
                ll_substitute(fmt, strings, n, out, size);
                return;
            }
        }
    }
    out[0] = '\0';
    for (i = 0; i < n; i++) {
        size_t len = strlen(out);
        _snprintf(out + len, size - len, "%s%s", i ? ", " : "", strings[i]);
        out[size - 1] = '\0';
    }
}

/*
 * Returns the time of a record in units of 100 ns since 1601.
 */
static ULONGLONG ll_time(const EVENTLOGRECORD *r)
{
    return ((ULONGLONG)r->TimeGenerated + 11644473600ULL) * 10000000ULL;
}

/*
 * Returns TRUE if a record passes the ID and type filters.
 */
static BOOL ll_match(const struct ll_opts *o, const EVENTLOGRECORD *r)
{
    DWORD id = r->EventID & 0xFFFF;
    char letter;

    ll_type_name(r->EventType, &letter);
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
static void ll_print(struct ll_cache *c, const struct ll_opts *o, const EVENTLOGRECORD *r)
{
    const char *source = (const char *)(r + 1);
    const char *computer = source + strlen(source) + 1;
    DWORD id = r->EventID & 0xFFFF;
    ULONGLONG t = ll_time(r);
    char letter, when[32], user[512], msg[16384];
    const char *type = ll_type_name(r->EventType, &letter);
    FILETIME ft;

    ft.dwLowDateTime = (DWORD)t;
    ft.dwHighDateTime = (DWORD)(t >> 32);
    nb_format_filetime(&ft, when);
    lstrcpyA(user, "N/A");
    if (r->UserSidLength > 0)
        nb_sid_to_name(o->machine, (PSID)((const BYTE *)r + r->UserSidOffset), user,
                       sizeof user);
    ll_message(c, o, r, source, msg, sizeof msg);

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

/*
 * Reads the log in one direction and calls fn for each record that
 * passes the filters, until fn returns FALSE. ctx goes to fn.
 */
static void ll_walk(HANDLE log, read_log_fn read_log, const struct ll_opts *o, BOOL forwards,
                    BOOL (*fn)(void *ctx, const EVENTLOGRECORD *r), void *ctx)
{
    DWORD size = 64 * 1024, read, needed;
    BYTE *buf = (BYTE *)nb_alloc(size);
    BOOL done = FALSE;

    while (buf != NULL && !done) {
        BYTE *p;
        DWORD flags = EVENTLOG_SEQUENTIAL_READ |
                      (forwards ? EVENTLOG_FORWARDS_READ : EVENTLOG_BACKWARDS_READ);
        if (!read_log(log, flags, 0, buf, size, &read, &needed)) {
            DWORD err = GetLastError();
            if (err == ERROR_INSUFFICIENT_BUFFER) {
                BYTE *nbuf = (BYTE *)nb_realloc(buf, needed);
                if (nbuf == NULL)
                    break;
                buf = nbuf;
                size = needed;
                continue;
            }
            if (err != ERROR_HANDLE_EOF)
                nb_win_error("loglist", "cannot read the event log", err);
            break;
        }
        for (p = buf; p < buf + read; p += ((EVENTLOGRECORD *)p)->Length) {
            const EVENTLOGRECORD *r = (const EVENTLOGRECORD *)p;
            if (o->min_time != 0 && ll_time(r) < o->min_time) {
                if (!forwards) {
                    done = TRUE;
                    break;
                }
                continue;
            }
            if (ll_match(o, r) && !fn(ctx, r)) {
                done = TRUE;
                break;
            }
        }
    }
    nb_free(buf);
}

/* State of a walk that prints records. */
struct ll_print_ctx {
    struct ll_cache cache;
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

    if (r->RecordNumber < pc->first)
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
    open_log_fn open_log = (open_log_fn)(void *)nb_proc("advapi32.dll", "OpenEventLogA");
    read_log_fn read_log = (read_log_fn)(void *)nb_proc("advapi32.dll", "ReadEventLogA");
    close_log_fn close_log = (close_log_fn)(void *)nb_proc("advapi32.dll", "CloseEventLog");
    struct ll_opts o;
    struct ll_print_ctx pc;
    HANDLE log;

    if (!ll_options(argc, argv, &o)) {
        ll_usage();
        return 1;
    }
    if (open_log == NULL || read_log == NULL || close_log == NULL || !nb_nt_at_least(3, 10)) {
        fprintf(stderr, "loglist: this Windows does not have event logs\n");
        return 1;
    }
    log = open_log(o.machine, o.log);
    if (log == NULL) {
        nb_win_error("loglist", "cannot open the event log", GetLastError());
        return 1;
    }
    memset(&pc, 0, sizeof pc);
    pc.o = &o;
    pc.limit = o.count;

    if (o.reverse && o.count > 0) {
        /* Find the oldest of the newest "count" records, then show from
         * it forwards. */
        ll_walk(log, read_log, &o, FALSE, ll_count_fn, &pc);
        close_log(log);
        log = open_log(o.machine, o.log);
        if (log == NULL) {
            nb_win_error("loglist", "cannot open the event log", GetLastError());
            return 1;
        }
        pc.shown = 0;
        if (!pc.found)
            pc.first = 0;
    }
    ll_walk(log, read_log, &o, o.reverse, ll_print_fn, &pc);
    ll_cache_clear(&pc.cache);
    close_log(log);
    return 0;
}
