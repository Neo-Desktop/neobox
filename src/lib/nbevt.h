/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * nbevt.h - Reads the classic event logs (Windows NT 3.1 and later)
 * and makes the message text of a record. ADVAPI32 event log functions
 * load at run time, because Windows 9x has no event logs.
 */
#ifndef NB_EVT_H
#define NB_EVT_H

#include <windows.h>

#define NB_EVT_MAX_MODULES 8

/* The message files of the last event source. Set to zero before use. */
struct nb_evt_cache {
    char log[64];
    char source[256];
    HMODULE modules[NB_EVT_MAX_MODULES];
    int count;
};

/* Called for each record. Return FALSE to stop. */
typedef BOOL (*nb_evt_fn)(void *ctx, const EVENTLOGRECORD *r);

/*
 * Reads the log "log" of the computer "machine" (NULL: this computer)
 * and calls fn for each record. forwards selects the oldest record
 * first. If min_time is not 0, the walk does not give records older
 * than min_time (100 ns units since 1601). Returns ERROR_SUCCESS,
 * ERROR_CALL_NOT_IMPLEMENTED if this Windows has no event logs, or the
 * error of OpenEventLog or ReadEventLog.
 */
DWORD nb_evt_walk(const char *machine, const char *log, BOOL forwards, ULONGLONG min_time,
                  nb_evt_fn fn, void *ctx);

/*
 * Returns TRUE if this Windows has event logs.
 */
BOOL nb_evt_available(void);

/*
 * Returns the time of a record, in 100 ns units since 1601.
 */
ULONGLONG nb_evt_time(const EVENTLOGRECORD *r);

/*
 * Returns the source name of a record.
 */
const char *nb_evt_source(const EVENTLOGRECORD *r);

/*
 * Returns insertion string number index (from 0) of a record, or "" if
 * the record has fewer strings.
 */
const char *nb_evt_string(const EVENTLOGRECORD *r, int index);

/*
 * Returns the type name of an event ("ERROR", "WARNING" and so on).
 * *letter gets its filter letter: e, w, i, s or f.
 */
const char *nb_evt_type_name(WORD type, char *letter);

/*
 * Makes the message text of a record of the log "log" into out. With
 * local FALSE (a remote log), or if no message file has the event, the
 * text is the list of insertion strings.
 */
void nb_evt_message(struct nb_evt_cache *c, const char *log, const EVENTLOGRECORD *r,
                    BOOL local, char *out, size_t size);

/*
 * Releases the message files in the cache.
 */
void nb_evt_cache_clear(struct nb_evt_cache *c);

#endif
