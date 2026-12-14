/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * watchdir.cpp - The "watchdir" applet. Shows the changes to the files
 * in a folder while they occur: added, removed, changed and renamed
 * files.
 *
 * The functions are the same as those of FolderChangesView.
 *
 * Usage: watchdir [-s] [-t seconds] [-n count] [-c] [folder]
 *   -s  Also watch the subfolders.
 *   -t  Stop after this number of seconds.
 *   -n  Stop after this number of changes.
 *   -c  Write CSV.
 *
 * The default folder is the current folder. Push Ctrl+C to stop.
 *
 * On the NT family, the applet uses ReadDirectoryChangesW and shows
 * each file. Windows 9x does not have this function. There, the applet
 * uses FindFirstChangeNotificationA and shows only that the folder
 * changed.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbutil.h"

typedef BOOL(WINAPI *wd_cancel_fn)(HANDLE);
typedef BOOL(WINAPI *wd_read_fn)(HANDLE, LPVOID, DWORD, BOOL, DWORD, LPDWORD, LPOVERLAPPED,
                                 LPOVERLAPPED_COMPLETION_ROUTINE);

/* The options of the applet. */
struct wd_opts {
    BOOL subtree;        /* -s */
    BOOL csv;            /* -c */
    DWORD seconds;       /* -t, or 0 */
    unsigned long count; /* -n, or 0 */
    const char *folder;  /* The folder. */
};

/* Set by the console control handler when the user pushes Ctrl+C. */
static volatile LONG wd_stop;

/*
 * Console control handler: asks the applet to stop.
 */
static BOOL WINAPI wd_ctrl(DWORD type)
{
    (void)type;
    InterlockedExchange((LONG *)&wd_stop, 1);
    return TRUE;
}

/*
 * Returns the name of a FILE_ACTION_* value.
 */
static const char *wd_action(DWORD action)
{
    switch (action) {
    case FILE_ACTION_ADDED:
        return "Added";
    case FILE_ACTION_REMOVED:
        return "Removed";
    case FILE_ACTION_MODIFIED:
        return "Changed";
    case FILE_ACTION_RENAMED_OLD_NAME:
        return "Renamed from";
    case FILE_ACTION_RENAMED_NEW_NAME:
        return "Renamed to";
    default:
        return "?";
    }
}

/*
 * Writes one change: the local time, the action and the file name.
 */
static void wd_show(const struct wd_opts *o, const char *action, const char *name)
{
    SYSTEMTIME st;
    char when[32];

    GetLocalTime(&st);
    sprintf(when, "%02u:%02u:%02u.%03u", st.wHour, st.wMinute, st.wSecond,
            st.wMilliseconds);
    if (o->csv) {
        nb_csv_field(when, FALSE);
        nb_csv_field(action, FALSE);
        nb_csv_field(name, TRUE);
    } else {
        printf("%s  %-12s %s\n", when, action, name);
    }
    fflush(stdout);
}

/*
 * Returns the number of milliseconds to wait for the next change, from
 * the stop time (0: no stop time). Returns 0 when the time is over.
 */
static DWORD wd_wait_ms(DWORD stop_tick)
{
    DWORD now;

    if (stop_tick == 0)
        return 500;
    now = GetTickCount();
    if ((LONG)(stop_tick - now) <= 0)
        return 0;
    return stop_tick - now < 500 ? stop_tick - now : 500;
}

/*
 * Watches the folder with ReadDirectoryChangesW (NT family). Returns
 * the exit code.
 */
static int wd_watch_nt(const struct wd_opts *o, wd_read_fn read_changes)
{
    static DWORD buf[16384];
    DWORD filter = FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME |
                   FILE_NOTIFY_CHANGE_SIZE | FILE_NOTIFY_CHANGE_LAST_WRITE |
                   FILE_NOTIFY_CHANGE_ATTRIBUTES;
    DWORD stop_tick = o->seconds ? GetTickCount() + o->seconds * 1000 : 0;
    unsigned long shown = 0;
    OVERLAPPED ov;
    HANDLE dir;
    DWORD got, wait;
    BOOL pending = FALSE;

    dir = CreateFileA(o->folder, FILE_LIST_DIRECTORY,
                      FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
                      FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED, NULL);
    if (dir == INVALID_HANDLE_VALUE) {
        nb_win_error("watchdir", o->folder, GetLastError());
        return 1;
    }
    memset(&ov, 0, sizeof ov);
    ov.hEvent = CreateEventA(NULL, TRUE, FALSE, NULL);
    while (!wd_stop) {
        if (!pending) {
            ResetEvent(ov.hEvent);
            if (!read_changes(dir, buf, sizeof buf, o->subtree, filter, NULL, &ov, NULL)) {
                nb_win_error("watchdir", "cannot watch the folder", GetLastError());
                break;
            }
            pending = TRUE;
        }
        wait = wd_wait_ms(stop_tick);
        if (wait == 0)
            break;
        if (WaitForSingleObject(ov.hEvent, wait) != WAIT_OBJECT_0)
            continue;
        pending = FALSE;
        if (!GetOverlappedResult(dir, &ov, &got, FALSE) || got == 0) {
            wd_show(o, "Overflow", "(too many changes; some are not shown)");
            continue;
        }
        {
            const BYTE *p = (const BYTE *)buf;
            for (;;) {
                const FILE_NOTIFY_INFORMATION *fi = (const FILE_NOTIFY_INFORMATION *)p;
                char name[MAX_PATH * 2];
                nb_wide_to_ansi(fi->FileName, (int)(fi->FileNameLength / sizeof(WCHAR)), name,
                                sizeof name);
                wd_show(o, wd_action(fi->Action), name);
                if (o->count != 0 && ++shown >= o->count) {
                    InterlockedExchange((LONG *)&wd_stop, 1);
                    break;
                }
                if (fi->NextEntryOffset == 0)
                    break;
                p += fi->NextEntryOffset;
            }
        }
    }
    if (pending) {
        /* CancelIo is not in Windows 95. This function runs only on NT. */
        wd_cancel_fn cancel = (wd_cancel_fn)(void *)nb_proc("kernel32.dll", "CancelIo");
        if (cancel != NULL)
            cancel(dir);
        WaitForSingleObject(ov.hEvent, 1000);
    }
    CloseHandle(ov.hEvent);
    CloseHandle(dir);
    return 0;
}

/*
 * Watches the folder with FindFirstChangeNotificationA (Windows 9x).
 * This shows only that the folder changed. Returns the exit code.
 */
static int wd_watch_9x(const struct wd_opts *o)
{
    DWORD stop_tick = o->seconds ? GetTickCount() + o->seconds * 1000 : 0;
    unsigned long shown = 0;
    HANDLE h;
    DWORD wait;

    h = FindFirstChangeNotificationA(o->folder, o->subtree,
                                     FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME |
                                         FILE_NOTIFY_CHANGE_SIZE |
                                         FILE_NOTIFY_CHANGE_LAST_WRITE);
    if (h == INVALID_HANDLE_VALUE) {
        nb_win_error("watchdir", o->folder, GetLastError());
        return 1;
    }
    while (!wd_stop) {
        wait = wd_wait_ms(stop_tick);
        if (wait == 0)
            break;
        if (WaitForSingleObject(h, wait) != WAIT_OBJECT_0)
            continue;
        wd_show(o, "Changed", o->folder);
        if (o->count != 0 && ++shown >= o->count)
            break;
        if (!FindNextChangeNotification(h))
            break;
    }
    FindCloseChangeNotification(h);
    return 0;
}

/*
 * Entry function of the "watchdir" applet.
 */
int nb_applet_watchdir(int argc, char **argv)
{
    wd_read_fn read_changes =
        (wd_read_fn)(void *)nb_proc("kernel32.dll", "ReadDirectoryChangesW");
    struct wd_opts o;
    struct nb_getopt go;
    unsigned long n;
    BOOL bad = FALSE;
    int c, rc;

    memset(&o, 0, sizeof o);
    o.folder = ".";
    memset(&go, 0, sizeof go);
    while ((c = nb_getopt(argc, argv, "st:n:c", &go)) != -1) {
        if (c == 's')
            o.subtree = TRUE;
        else if (c == 'c')
            o.csv = TRUE;
        else if (c == 't' && nb_parse_ulong(go.arg, &n))
            o.seconds = (DWORD)n;
        else if (c == 'n' && nb_parse_ulong(go.arg, &n))
            o.count = n;
        else
            bad = TRUE;
    }
    if (bad || argc - go.index > 1) {
        fprintf(stderr, "Usage: watchdir [-s] [-t seconds] [-n count] [-c] [folder]\n"
                        "  -s  Also watch the subfolders.\n"
                        "  -t  Stop after this number of seconds.\n"
                        "  -n  Stop after this number of changes.\n"
                        "  -c  Write CSV.\n");
        return 2;
    }
    if (go.index < argc)
        o.folder = argv[go.index];

    wd_stop = 0;
    SetConsoleCtrlHandler(wd_ctrl, TRUE);
    if (o.csv)
        printf("\"Time\",\"Action\",\"File\"\n");
    else
        fprintf(stderr, "Watching %s. Push Ctrl+C to stop.\n", o.folder);
    fflush(stdout);
    if (read_changes != NULL && !nb_is_win9x())
        rc = wd_watch_nt(&o, read_changes);
    else
        rc = wd_watch_9x(&o);
    SetConsoleCtrlHandler(wd_ctrl, FALSE);
    return rc;
}
