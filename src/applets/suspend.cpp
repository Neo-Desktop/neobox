/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * suspend.cpp - The "suspend" applet. Suspends or resumes processes.
 *
 * The functions are the same as those of PsSuspend.
 *
 * Usage: suspend [-r] name | pid ...
 *   -r  Resume the processes.
 *
 * The applet uses the first method that Windows has:
 *   1. NtSuspendProcess and NtResumeProcess (Windows XP and later).
 *   2. SuspendThread and ResumeThread on each thread. OpenThread is in
 *      Windows ME and Windows 2000 and later. NtOpenThread is in
 *      Windows NT 3.1 and later.
 * Windows 95 and 98 cannot open the thread of another process. Thus the
 * applet does not operate on these versions.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbproc.h"
#include "../lib/nbutil.h"

#ifndef PROCESS_SUSPEND_RESUME
#define PROCESS_SUSPEND_RESUME 0x0800
#endif
#ifndef THREAD_SUSPEND_RESUME
#define THREAD_SUSPEND_RESUME 0x0002
#endif

typedef LONG(WINAPI *nt_proc_fn)(HANDLE);
typedef HANDLE(WINAPI *open_thread_fn)(DWORD, BOOL, DWORD);

/* Object attributes for NtOpenThread. */
struct sp_oa {
    ULONG length;
    HANDLE root;
    PVOID name;
    ULONG attributes;
    PVOID sd;
    PVOID sqos;
};

/* Client ID for NtOpenThread. */
struct sp_cid {
    HANDLE pid;
    HANDLE tid;
};

typedef LONG(WINAPI *nt_open_thread_fn)(PHANDLE, ACCESS_MASK, struct sp_oa *,
                                        struct sp_cid *);

/*
 * Writes the usage text to standard error.
 */
static void suspend_usage(void)
{
    fprintf(stderr, "Usage: suspend [-r] name | pid ...\n"
                    "  -r  Resume the processes.\n");
}

/*
 * Opens a thread for suspend and resume, with OpenThread or
 * NtOpenThread. Returns NULL if neither is present or both fail.
 */
static HANDLE sp_open_thread(DWORD pid, DWORD tid)
{
    open_thread_fn open_thread =
        (open_thread_fn)(void *)nb_proc("kernel32.dll", "OpenThread");
    nt_open_thread_fn nt_open_thread;
    struct sp_oa oa;
    struct sp_cid cid;
    HANDLE h = NULL;

    if (open_thread != NULL)
        return open_thread(THREAD_SUSPEND_RESUME, FALSE, tid);
    nt_open_thread = (nt_open_thread_fn)(void *)nb_proc("ntdll.dll", "NtOpenThread");
    if (nt_open_thread == NULL) {
        SetLastError(ERROR_CALL_NOT_IMPLEMENTED);
        return NULL;
    }
    memset(&oa, 0, sizeof oa);
    oa.length = sizeof oa;
    cid.pid = (HANDLE)(ULONG_PTR)pid;
    cid.tid = (HANDLE)(ULONG_PTR)tid;
    if (nt_open_thread(&h, THREAD_SUSPEND_RESUME, &oa, &cid) < 0) {
        SetLastError(ERROR_ACCESS_DENIED);
        return NULL;
    }
    return h;
}

/*
 * Suspends or resumes all threads of a process, one at a time.
 * Returns 0 if correct, else a Windows error code.
 */
static DWORD sp_by_threads(const struct nb_proc *p, BOOL resume)
{
    DWORD i;
    DWORD err = 0;
    DWORD done = 0;

    if (p->thread_count == 0)
        return ERROR_CALL_NOT_IMPLEMENTED;
    for (i = 0; i < p->thread_count; i++) {
        HANDLE h = sp_open_thread(p->pid, p->threads[i].tid);
        DWORD r;
        if (h == NULL) {
            err = GetLastError();
            continue;
        }
        r = resume ? ResumeThread(h) : SuspendThread(h);
        if (r == (DWORD)-1)
            err = GetLastError();
        else
            done++;
        CloseHandle(h);
    }
    return done > 0 ? 0 : (err != 0 ? err : ERROR_GEN_FAILURE);
}

/*
 * Suspends or resumes one process. Returns TRUE if correct.
 */
static BOOL sp_one(const struct nb_proc *p, BOOL resume)
{
    nt_proc_fn nt_fn = (nt_proc_fn)(void *)nb_proc(
        "ntdll.dll", resume ? "NtResumeProcess" : "NtSuspendProcess");
    char name[MAX_PATH];
    char text[MAX_PATH + 64];
    DWORD err = ERROR_CALL_NOT_IMPLEMENTED;

    nb_proc_display_name(p, name, sizeof name);
    if (p->pid == GetCurrentProcessId())
        return FALSE;

    if (nt_fn != NULL) {
        HANDLE h = OpenProcess(PROCESS_SUSPEND_RESUME, FALSE, p->pid);
        if (h != NULL) {
            LONG status = nt_fn(h);
            CloseHandle(h);
            err = status >= 0 ? 0 : ERROR_ACCESS_DENIED;
        } else {
            err = GetLastError();
        }
    } else {
        err = sp_by_threads(p, resume);
    }

    if (err != 0) {
        sprintf(text, "cannot %s %s (%lu)", resume ? "resume" : "suspend", name,
                (unsigned long)p->pid);
        nb_win_error("suspend", text, err);
        return FALSE;
    }
    printf("Process %s (%lu) %s.\n", name, (unsigned long)p->pid,
           resume ? "resumed" : "suspended");
    return TRUE;
}

/*
 * Entry function of the "suspend" applet. Suspends or resumes each
 * process that the arguments name. Returns 0 if all operations were
 * correct, else 1.
 */
int nb_applet_suspend(int argc, char **argv)
{
    struct nb_getopt g;
    struct nb_proclist pl;
    BOOL resume = FALSE;
    int failures = 0;
    DWORD rc, i;
    int c, a;

    memset(&g, 0, sizeof g);
    while ((c = nb_getopt(argc, argv, "rh?", &g)) != -1) {
        if (c == 'r') {
            resume = TRUE;
        } else {
            suspend_usage();
            return c == 'h' ? 0 : 1;
        }
    }
    if (g.index >= argc) {
        suspend_usage();
        return 1;
    }

    nb_enable_privilege("SeDebugPrivilege");
    rc = nb_proc_snapshot(&pl, TRUE);
    if (rc != 0) {
        nb_win_error("suspend", "cannot read the process list", rc);
        return 1;
    }
    for (a = g.index; a < argc; a++) {
        BOOL found = FALSE;
        for (i = 0; i < pl.count; i++) {
            if (!nb_proc_match(&pl.procs[i], argv[a], TRUE))
                continue;
            found = TRUE;
            if (!sp_one(&pl.procs[i], resume))
                failures++;
        }
        if (!found) {
            fprintf(stderr, "suspend: process %s was not found\n", argv[a]);
            failures++;
        }
    }
    nb_proc_free(&pl);
    return failures == 0 ? 0 : 1;
}
