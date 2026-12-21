/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * nbproc.cpp - A snapshot of the processes and threads of the computer.
 */
#include <stddef.h>
#include <string.h>
#include <windows.h>
#include <tlhelp32.h>

#include "nbproc.h"
#include "nbutil.h"

/* NtQuerySystemInformation class for processes and threads. */
#define NB_SYSTEM_PROCESS_INFORMATION 5
/* NTSTATUS: the buffer is too small. */
#define NB_STATUS_INFO_LENGTH_MISMATCH ((LONG)0xC0000004L)

/* A counted UTF-16 string (UNICODE_STRING). */
struct nb_ustr {
    USHORT length;     /* Length in bytes, without a NUL. */
    USHORT max_length; /* Size of the buffer in bytes. */
    WCHAR *buffer;     /* The characters. */
};

/*
 * One process entry of SystemProcessInformation. Windows NT 3.x and
 * 4.0 do not have io_counters: their thread entries start at the
 * offset of io_counters.
 */
struct nb_spi {
    ULONG next;
    ULONG nthreads;
    LARGE_INTEGER reserved[3];
    LARGE_INTEGER create_time;
    LARGE_INTEGER user_time;
    LARGE_INTEGER kernel_time;
    struct nb_ustr name;
    LONG base_priority;
    HANDLE pid;
    HANDLE ppid;
    ULONG handles;
    ULONG session;
    ULONG_PTR key;
    SIZE_T peak_virtual;
    SIZE_T virtual_size;
    ULONG faults;
    SIZE_T peak_ws;
    SIZE_T ws;
    SIZE_T peak_paged;
    SIZE_T paged;
    SIZE_T peak_nonpaged;
    SIZE_T nonpaged;
    SIZE_T pagefile;
    SIZE_T peak_pagefile;
    SIZE_T private_pages;
    IO_COUNTERS io_counters;
};

/* One thread entry of SystemProcessInformation. */
struct nb_sti {
    LARGE_INTEGER kernel_time;
    LARGE_INTEGER user_time;
    LARGE_INTEGER create_time;
    ULONG wait_time;
    PVOID start_address;
    HANDLE client_pid;
    HANDLE client_tid;
    LONG priority;
    LONG base_priority;
    ULONG cswitch;
    ULONG state;
    ULONG wait_reason;
};

/*
 * Returns the 64-bit value of a LARGE_INTEGER.
 */
static ULONGLONG nb_li(const LARGE_INTEGER *li)
{
    return ((ULONGLONG)(DWORD)li->HighPart << 32) | li->LowPart;
}

/*
 * Makes the snapshot with NtQuerySystemInformation (NT family).
 * Returns 0 if correct, else a Windows error code.
 */
static DWORD nb_snapshot_nt(struct nb_proclist *pl, BOOL want_threads)
{
    typedef LONG(WINAPI * nqsi_fn)(ULONG, PVOID, ULONG, PULONG);
    nqsi_fn nqsi = (nqsi_fn)(void *)nb_proc("ntdll.dll", "NtQuerySystemInformation");
    ULONG size = 256 * 1024;
    ULONG ret = 0;
    BYTE *buf = NULL;
    LONG status;
    BYTE *p;
    DWORD n;
    size_t thread_offset;

    if (nqsi == NULL)
        return ERROR_CALL_NOT_IMPLEMENTED;

    for (;;) {
        buf = (BYTE *)nb_alloc(size);
        if (buf == NULL)
            return ERROR_NOT_ENOUGH_MEMORY;
        status = nqsi(NB_SYSTEM_PROCESS_INFORMATION, buf, size, &ret);
        if (status != NB_STATUS_INFO_LENGTH_MISMATCH)
            break;
        nb_free(buf);
        size = (ret > size ? ret : size) * 2;
    }
    if (status < 0) {
        nb_free(buf);
        return ERROR_GEN_FAILURE;
    }

    /* NT 3.x and 4.0: the thread entries start at io_counters. */
    thread_offset = nb_nt_at_least(5, 0) ? sizeof(struct nb_spi)
                                         : offsetof(struct nb_spi, io_counters);

    /* Count the processes. */
    n = 0;
    for (p = buf;; p += ((struct nb_spi *)p)->next) {
        n++;
        if (((struct nb_spi *)p)->next == 0)
            break;
    }
    pl->procs = (struct nb_proc *)nb_alloc(n * sizeof(struct nb_proc));
    if (pl->procs == NULL) {
        nb_free(buf);
        return ERROR_NOT_ENOUGH_MEMORY;
    }
    pl->count = n;
    pl->detailed = TRUE;

    n = 0;
    for (p = buf;; p += ((struct nb_spi *)p)->next) {
        const struct nb_spi *s = (const struct nb_spi *)p;
        struct nb_proc *d = &pl->procs[n++];

        d->pid = (DWORD)(ULONG_PTR)s->pid;
        d->ppid = (DWORD)(ULONG_PTR)s->ppid;
        nb_wide_to_ansi(s->name.buffer, s->name.length / 2, d->name, sizeof d->name);
        d->pri = s->base_priority;
        d->nthreads = s->nthreads;
        d->handles = s->handles;
        d->kernel = nb_li(&s->kernel_time);
        d->user = nb_li(&s->user_time);
        d->create = nb_li(&s->create_time);
        d->virt = s->virtual_size;
        d->peak_virt = s->peak_virtual;
        d->ws = s->ws;
        d->peak_ws = s->peak_ws;
        d->priv = s->pagefile;
        d->peak_priv = s->peak_pagefile;
        d->paged = s->paged;
        d->nonpaged = s->nonpaged;
        d->faults = s->faults;

        if (want_threads && s->nthreads > 0) {
            const struct nb_sti *t = (const struct nb_sti *)(p + thread_offset);
            DWORD i;

            d->threads = (struct nb_thread *)nb_alloc(s->nthreads * sizeof(struct nb_thread));
            if (d->threads != NULL) {
                d->thread_count = s->nthreads;
                for (i = 0; i < s->nthreads; i++) {
                    d->threads[i].tid = (DWORD)(ULONG_PTR)t[i].client_tid;
                    d->threads[i].pri = t[i].priority;
                    d->threads[i].base_pri = t[i].base_priority;
                    d->threads[i].cswitch = t[i].cswitch;
                    d->threads[i].state = t[i].state;
                    d->threads[i].wait_reason = t[i].wait_reason;
                    d->threads[i].kernel = nb_li(&t[i].kernel_time);
                    d->threads[i].user = nb_li(&t[i].user_time);
                    d->threads[i].create = nb_li(&t[i].create_time);
                }
            }
        }
        if (s->next == 0)
            break;
    }
    nb_free(buf);
    return 0;
}

/*
 * Makes the snapshot with the Toolhelp32 functions (Windows 9x, and
 * Windows 2000 and later). Returns 0 if correct, else a Windows error
 * code.
 */
static DWORD nb_snapshot_toolhelp(struct nb_proclist *pl, BOOL want_threads)
{
    typedef HANDLE(WINAPI * snap_fn)(DWORD, DWORD);
    typedef BOOL(WINAPI * pwalk_fn)(HANDLE, PROCESSENTRY32 *);
    typedef BOOL(WINAPI * twalk_fn)(HANDLE, THREADENTRY32 *);
    snap_fn snap = (snap_fn)(void *)nb_proc("kernel32.dll", "CreateToolhelp32Snapshot");
    pwalk_fn pfirst = (pwalk_fn)(void *)nb_proc("kernel32.dll", "Process32First");
    pwalk_fn pnext = (pwalk_fn)(void *)nb_proc("kernel32.dll", "Process32Next");
    twalk_fn tfirst = (twalk_fn)(void *)nb_proc("kernel32.dll", "Thread32First");
    twalk_fn tnext = (twalk_fn)(void *)nb_proc("kernel32.dll", "Thread32Next");
    HANDLE h;
    PROCESSENTRY32 pe;
    THREADENTRY32 te;
    DWORD cap = 64;
    BOOL ok;
    DWORD i;

    if (snap == NULL || pfirst == NULL || pnext == NULL)
        return ERROR_CALL_NOT_IMPLEMENTED;
    h = snap(TH32CS_SNAPPROCESS | (want_threads ? TH32CS_SNAPTHREAD : 0), 0);
    if (h == INVALID_HANDLE_VALUE)
        return GetLastError();

    pl->procs = (struct nb_proc *)nb_alloc(cap * sizeof(struct nb_proc));
    if (pl->procs == NULL) {
        CloseHandle(h);
        return ERROR_NOT_ENOUGH_MEMORY;
    }
    memset(&pe, 0, sizeof pe);
    pe.dwSize = sizeof pe;
    for (ok = pfirst(h, &pe); ok; ok = pnext(h, &pe)) {
        struct nb_proc *d;
        if (pl->count == cap) {
            struct nb_proc *np = (struct nb_proc *)nb_realloc(
                pl->procs, cap * 2 * sizeof(struct nb_proc));
            if (np == NULL)
                break;
            pl->procs = np;
            cap *= 2;
        }
        d = &pl->procs[pl->count++];
        d->pid = pe.th32ProcessID;
        d->ppid = pe.th32ParentProcessID;
        /* On 9x, szExeFile has the full path. */
        lstrcpynA(d->name, nb_base_name(pe.szExeFile), sizeof d->name);
        d->pri = pe.pcPriClassBase;
        d->nthreads = pe.cntThreads;
        pe.dwSize = sizeof pe;
    }

    if (want_threads && tfirst != NULL && tnext != NULL) {
        memset(&te, 0, sizeof te);
        te.dwSize = sizeof te;
        for (ok = tfirst(h, &te); ok; ok = tnext(h, &te)) {
            for (i = 0; i < pl->count; i++) {
                struct nb_proc *d = &pl->procs[i];
                struct nb_thread *nt;
                if (d->pid != te.th32OwnerProcessID)
                    continue;
                nt = (struct nb_thread *)nb_realloc(
                    d->threads, (d->thread_count + 1) * sizeof(struct nb_thread));
                if (nt == NULL)
                    break;
                d->threads = nt;
                nt[d->thread_count].tid = te.th32ThreadID;
                nt[d->thread_count].base_pri = te.tpBasePri;
                nt[d->thread_count].pri = te.tpBasePri + te.tpDeltaPri;
                d->thread_count++;
                break;
            }
            te.dwSize = sizeof te;
        }
    }
    CloseHandle(h);
    pl->detailed = FALSE;
    return 0;
}

/*
 * Makes a snapshot of all processes. If want_threads is TRUE, the
 * snapshot also has the threads of each process. Returns 0 if the
 * snapshot is correct, else a Windows error code.
 */
DWORD nb_proc_snapshot(struct nb_proclist *pl, BOOL want_threads)
{
    DWORD rc;

    memset(pl, 0, sizeof *pl);
    if (nb_nt_at_least(3, 10)) {
        rc = nb_snapshot_nt(pl, want_threads);
        if (rc == 0)
            return 0;
        nb_proc_free(pl);
    }
    return nb_snapshot_toolhelp(pl, want_threads);
}

/*
 * Releases the memory of a snapshot.
 */
void nb_proc_free(struct nb_proclist *pl)
{
    DWORD i;

    for (i = 0; i < pl->count; i++)
        nb_free(pl->procs[i].threads);
    nb_free(pl->procs);
    memset(pl, 0, sizeof *pl);
}

/*
 * Returns TRUE if the process agrees with the pattern. The pattern is a
 * process ID or a name. A name agrees if it is the same as the image
 * name, with or without ".exe". If exact is FALSE, a name also agrees
 * if the image name starts with it. The comparison ignores case.
 */
BOOL nb_proc_match(const struct nb_proc *p, const char *pattern, BOOL exact)
{
    unsigned long pid;
    char name[MAX_PATH];
    size_t plen;

    if (nb_parse_ulong(pattern, &pid))
        return p->pid == (DWORD)pid;

    nb_proc_display_name(p, name, sizeof name);
    if (_stricmp(p->name, pattern) == 0 || _stricmp(name, pattern) == 0)
        return TRUE;
    if (exact)
        return FALSE;
    plen = strlen(pattern);
    return _strnicmp(name, pattern, plen) == 0;
}

/*
 * Writes the image name without ".exe" into buf. size is the size of
 * buf. Process 0 has the name "Idle".
 */
void nb_proc_display_name(const struct nb_proc *p, char *buf, size_t size)
{
    size_t len;

    if (p->name[0] == '\0') {
        lstrcpynA(buf, p->pid == 0 ? "Idle" : "?", (int)size);
        return;
    }
    lstrcpynA(buf, p->name, (int)size);
    len = strlen(buf);
    if (len > 4 && _stricmp(buf + len - 4, ".exe") == 0)
        buf[len - 4] = '\0';
}

/*
 * Finds the full path of the program of a process. Returns FALSE if
 * the path is not known.
 */
BOOL nb_proc_image_path(DWORD pid, char *path, DWORD size)
{
    typedef BOOL(WINAPI * query_fn)(HANDLE, DWORD, LPSTR, PDWORD);
    typedef DWORD(WINAPI * module_fn)(HANDLE, HMODULE, LPSTR, DWORD);
    typedef HANDLE(WINAPI * snap_fn)(DWORD, DWORD);
    typedef BOOL(WINAPI * first_fn)(HANDLE, MODULEENTRY32 *);
    query_fn query = (query_fn)(void *)nb_proc("kernel32.dll", "QueryFullProcessImageNameA");
    module_fn module = (module_fn)(void *)nb_proc("psapi.dll", "GetModuleFileNameExA");
    snap_fn snap = (snap_fn)(void *)nb_proc("kernel32.dll", "CreateToolhelp32Snapshot");
    first_fn first = (first_fn)(void *)nb_proc("kernel32.dll", "Module32First");
    HANDLE h;

    path[0] = '\0';
    if (pid == 0)
        return FALSE;
    if (query != NULL) {
        h = OpenProcess(0x1000 /* PROCESS_QUERY_LIMITED_INFORMATION */, FALSE, pid);
        if (h != NULL) {
            DWORD n = size;
            BOOL ok = query(h, 0, path, &n);
            CloseHandle(h);
            if (ok && path[0] != '\0')
                return TRUE;
        }
    }
    if (module != NULL) {
        h = OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, FALSE, pid);
        if (h != NULL) {
            DWORD n = module(h, NULL, path, size);
            CloseHandle(h);
            /* NT 4.0 can give "\SystemRoot\..." or "\??\C:\..." paths. */
            if (n > 4 && strncmp(path, "\\??\\", 4) == 0)
                memmove(path, path + 4, strlen(path + 4) + 1);
            if (n > 0 && path[1] == ':')
                return TRUE;
        }
    }
    if (snap != NULL && first != NULL) {
        h = snap(0x00000008 /* TH32CS_SNAPMODULE */, pid);
        if (h != INVALID_HANDLE_VALUE) {
            MODULEENTRY32 me;
            BOOL ok;
            memset(&me, 0, sizeof me);
            me.dwSize = sizeof me;
            ok = first(h, &me);
            CloseHandle(h);
            if (ok && me.szExePath[0] != '\0') {
                lstrcpynA(path, me.szExePath, (int)size);
                return TRUE;
            }
        }
    }
    path[0] = '\0';
    return FALSE;
}
