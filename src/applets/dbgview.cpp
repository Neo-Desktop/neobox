/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * dbgview.cpp - The "dbgview" applet. Shows the debug output of
 * programs (OutputDebugString) in the console.
 *
 * The functions are the same as those of the user-mode capture of
 * DebugView.
 *
 * Usage: dbgview [-g] [-t seconds] [-n count] [-p pid] [text]
 *   -g    Capture the output of services and other sessions too
 *         ("Global\" objects). This needs an administrator.
 *   -t    Stop after this number of seconds.
 *   -n    Stop after this number of messages.
 *   -p    Show only the messages of this process ID.
 *   text  Show only the messages that contain this text.
 *
 * The applet uses the DBWIN protocol: the shared memory "DBWIN_BUFFER"
 * and the events "DBWIN_BUFFER_READY" and "DBWIN_DATA_READY". Only one
 * program at a time can capture. Press Ctrl+C to stop.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbutil.h"

#define DV_BUFFER_SIZE 4096

/* The objects of the DBWIN protocol. */
struct dv_objects {
    HANDLE buffer_ready, data_ready, mapping;
    BYTE *view;
};

/*
 * Releases the objects in *o.
 */
static void dv_close(struct dv_objects *o)
{
    if (o->view != NULL)
        UnmapViewOfFile(o->view);
    if (o->mapping != NULL)
        CloseHandle(o->mapping);
    if (o->buffer_ready != NULL)
        CloseHandle(o->buffer_ready);
    if (o->data_ready != NULL)
        CloseHandle(o->data_ready);
    memset(o, 0, sizeof *o);
}

/*
 * Makes the objects of the DBWIN protocol. prefix is "" or "Global\".
 * Returns FALSE and writes the reason if another program captures the
 * output, or if the function cannot make the objects.
 */
static BOOL dv_open(struct dv_objects *o, const char *prefix)
{
    char name[64];

    memset(o, 0, sizeof *o);
    wsprintfA(name, "%sDBWIN_BUFFER_READY", prefix);
    o->buffer_ready = CreateEventA(NULL, FALSE, TRUE, name);
    if (o->buffer_ready != NULL && GetLastError() == ERROR_ALREADY_EXISTS) {
        fprintf(stderr, "dbgview: another debug monitor captures the output now\n");
        dv_close(o);
        return FALSE;
    }
    wsprintfA(name, "%sDBWIN_DATA_READY", prefix);
    o->data_ready = CreateEventA(NULL, FALSE, FALSE, name);
    wsprintfA(name, "%sDBWIN_BUFFER", prefix);
    o->mapping = CreateFileMappingA(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0,
                                    DV_BUFFER_SIZE, name);
    if (o->mapping != NULL)
        o->view = (BYTE *)MapViewOfFile(o->mapping, FILE_MAP_READ, 0, 0, DV_BUFFER_SIZE);
    if (o->buffer_ready == NULL || o->data_ready == NULL || o->view == NULL) {
        nb_win_error("dbgview", "cannot make the DBWIN objects", GetLastError());
        dv_close(o);
        return FALSE;
    }
    return TRUE;
}

/*
 * Writes the usage text.
 */
static void dv_usage(void)
{
    fprintf(stderr, "Usage: dbgview [-g] [-t seconds] [-n count] [-p pid] [text]\n"
                    "  -g    Also capture services and other sessions.\n"
                    "  -t    Stop after this number of seconds.\n"
                    "  -n    Stop after this number of messages.\n"
                    "  -p    Show only the messages of this process ID.\n"
                    "  text  Show only the messages that contain this text.\n");
}

/*
 * Entry function of the "dbgview" applet.
 */
int nb_applet_dbgview(int argc, char **argv)
{
    struct dv_objects o;
    struct nb_getopt go;
    unsigned long seconds = 0, limit = 0, pid = 0, shown = 0;
    const char *filter = NULL;
    BOOL global = FALSE, bad = FALSE, have_pid = FALSE;
    DWORD start;
    int c;

    memset(&go, 0, sizeof go);
    while ((c = nb_getopt(argc, argv, "gt:n:p:", &go)) != -1) {
        switch (c) {
        case 'g': global = TRUE; break;
        case 't': bad |= !nb_parse_ulong(go.arg, &seconds); break;
        case 'n': bad |= !nb_parse_ulong(go.arg, &limit); break;
        case 'p':
            bad |= !nb_parse_ulong(go.arg, &pid);
            have_pid = TRUE;
            break;
        default: bad = TRUE; break;
        }
    }
    if (bad || go.index < argc - 1) {
        dv_usage();
        return 2;
    }
    if (go.index == argc - 1)
        filter = argv[go.index];
    if (!dv_open(&o, global ? "Global\\" : ""))
        return 1;
    fprintf(stderr, "dbgview: capturing. Press Ctrl+C to stop.\n");
    start = GetTickCount();
    SetEvent(o.buffer_ready);
    for (;;) {
        DWORD wait = 250, rc;
        if (seconds != 0) {
            DWORD used = GetTickCount() - start;
            if (used >= seconds * 1000UL)
                break;
        }
        rc = WaitForSingleObject(o.data_ready, wait);
        if (rc == WAIT_OBJECT_0) {
            char text[DV_BUFFER_SIZE];
            DWORD from = *(const DWORD *)o.view;
            size_t n;
            memcpy(text, o.view + 4, DV_BUFFER_SIZE - 4);
            text[DV_BUFFER_SIZE - 4] = '\0';
            SetEvent(o.buffer_ready);
            n = strlen(text);
            while (n > 0 && (text[n - 1] == '\n' || text[n - 1] == '\r'))
                text[--n] = '\0';
            if ((have_pid && from != pid) || (filter != NULL && strstr(text, filter) == NULL))
                continue;
            {
                SYSTEMTIME st;
                GetLocalTime(&st);
                printf("%02u:%02u:%02u.%03u [%lu] %s\n", st.wHour, st.wMinute, st.wSecond,
                       st.wMilliseconds, (unsigned long)from, text);
                fflush(stdout);
            }
            if (limit != 0 && ++shown >= limit)
                break;
        } else if (rc != WAIT_TIMEOUT) {
            nb_win_error("dbgview", "wait failed", GetLastError());
            break;
        }
    }
    dv_close(&o);
    return 0;
}
