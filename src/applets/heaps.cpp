/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * heaps.cpp - The "heaps" applet. Shows the heaps of a process, with
 * the number and the size of their used and free blocks.
 *
 * The functions are the same as those of the heap list of HeapMemView.
 *
 * Usage: heaps [-m max] [-c] name|pid
 *   -m  Read at most this number of blocks of each heap (default
 *       200000). Reading blocks is slow on the NT family.
 *   -c  Write CSV.
 *
 * The applet uses the Tool Help functions Heap32ListFirst, Heap32First
 * and Heap32Next. Windows 95, 98, ME and Windows 2000 and later have
 * them. If they are not there or fail (Windows NT 4.0, Wine), the
 * applet reads the list of heaps from the process environment block
 * (PEB) on the NT family. Then it cannot count the blocks.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>
#include <tlhelp32.h>

#include "../applet.h"
#include "../lib/nbproc.h"
#include "../lib/nbutil.h"

typedef HANDLE(WINAPI *hp_snap_fn)(DWORD, DWORD);
typedef BOOL(WINAPI *hp_list_fn)(HANDLE, LPHEAPLIST32);
typedef BOOL(WINAPI *hp_first_fn)(LPHEAPENTRY32, DWORD, ULONG_PTR);
typedef BOOL(WINAPI *hp_next_fn)(LPHEAPENTRY32);

/* The Tool Help functions of the applet. */
struct hp_api {
    hp_snap_fn snapshot; /* CreateToolhelp32Snapshot */
    hp_list_fn list_first; /* Heap32ListFirst */
    hp_list_fn list_next;  /* Heap32ListNext */
    hp_first_fn first;     /* Heap32First */
    hp_next_fn next;       /* Heap32Next */
};

typedef LONG(WINAPI *hp_query_fn)(HANDLE, ULONG, PVOID, ULONG, PULONG);

/* The start of PROCESS_BASIC_INFORMATION. */
struct hp_basic {
    LONG exit_status;
    PVOID peb;
    ULONG_PTR rest[4];
};

/* The totals of one heap. */
struct hp_total {
    DWORD used, free_count, moveable; /* Numbers of blocks. */
    ULONGLONG used_bytes, free_bytes; /* Sizes of the blocks. */
    BOOL partial;                     /* TRUE if -m stopped the count. */
};

/*
 * Finds the process ID for a name or a number. Returns 0 if no process
 * matches, and writes the process name into name (size bytes).
 */
static DWORD hp_find(const char *text, char *name, size_t size)
{
    struct nb_proclist pl;
    DWORD i, pid = 0;

    if (nb_proc_snapshot(&pl, FALSE) != 0)
        return 0;
    for (i = 0; i < pl.count; i++) {
        if (nb_proc_match(&pl.procs[i], text, FALSE)) {
            pid = pl.procs[i].pid;
            nb_proc_display_name(&pl.procs[i], name, size);
            break;
        }
    }
    nb_proc_free(&pl);
    return pid;
}

/*
 * Counts the blocks of one heap. Reads at most max blocks.
 */
static void hp_count(const struct hp_api *api, DWORD pid, ULONG_PTR heap, unsigned long max,
                     struct hp_total *t)
{
    HEAPENTRY32 he;
    unsigned long n = 0;

    memset(t, 0, sizeof *t);
    memset(&he, 0, sizeof he);
    he.dwSize = sizeof he;
    if (!api->first(&he, pid, heap))
        return;
    do {
        if (he.dwFlags & LF32_FREE) {
            t->free_count++;
            t->free_bytes += he.dwBlockSize;
        } else {
            t->used++;
            t->used_bytes += he.dwBlockSize;
            if (he.dwFlags & LF32_MOVEABLE)
                t->moveable++;
        }
        if (++n >= max) {
            t->partial = TRUE;
            break;
        }
        he.dwSize = sizeof he;
    } while (api->next(&he));
}

/*
 * Reads the heap handles of a process from its PEB (NT family). Writes
 * at most max handles into heaps and the default heap into *def.
 * Returns the number of heaps, or 0 on failure. A 32-bit neobox can
 * read only 32-bit processes.
 */
static DWORD hp_peb_heaps(DWORD pid, ULONG_PTR *heaps, DWORD max, ULONG_PTR *def)
{
    hp_query_fn query = (hp_query_fn)(void *)nb_proc("ntdll.dll", "NtQueryInformationProcess");
    ULONG_PTR peb = 0, list = 0;
    ULONG count = 0;
    SIZE_T got;
    HANDLE h;
    DWORD off_def, off_count, off_list;

    if (query == NULL)
        return 0;
    h = OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, FALSE, pid);
    if (h == NULL)
        return 0;
    if (nb_is_wow64()) {
        /* ProcessWow64Information (26) gives the 32-bit PEB, or 0 for a
         * 64-bit process. */
        if (query(h, 26, &peb, sizeof peb, NULL) != 0)
            peb = 0;
    }
    if (peb == 0) {
        /* ProcessBasicInformation. In a 32-bit caller on 64-bit Windows
         * (WOW64), the system gives the 32-bit PEB of a 32-bit process. */
        struct hp_basic bi;
        memset(&bi, 0, sizeof bi);
        if (query(h, 0, &bi, sizeof bi, NULL) == 0)
            peb = (ULONG_PTR)bi.peb;
    }
    /* The offsets of ProcessHeap, NumberOfHeaps and ProcessHeaps. */
    if (sizeof(void *) == 8) {
        off_def = 0x30;
        off_count = 0xE8;
        off_list = 0xF0;
    } else {
        off_def = 0x18;
        off_count = 0x88;
        off_list = 0x90;
    }
    if (peb == 0 ||
        !ReadProcessMemory(h, (LPCVOID)(peb + off_def), def, sizeof *def, &got) ||
        !ReadProcessMemory(h, (LPCVOID)(peb + off_count), &count, sizeof count, &got) ||
        !ReadProcessMemory(h, (LPCVOID)(peb + off_list), &list, sizeof list, &got) ||
        list == 0) {
        CloseHandle(h);
        return 0;
    }
    if (count > max)
        count = max;
    if (!ReadProcessMemory(h, (LPCVOID)list, heaps, count * sizeof *heaps, &got))
        count = 0;
    CloseHandle(h);
    return count;
}

/*
 * Writes the heaps from the PEB, without block counts. Returns the exit
 * code.
 */
static int hp_show_peb(DWORD pid, const char *name, BOOL csv)
{
    static ULONG_PTR heaps[1024];
    ULONG_PTR def = 0;
    DWORD n = nb_is_win9x() ? 0 : hp_peb_heaps(pid, heaps, 1024, &def), i;

    if (n == 0)
        return 1;
    if (csv)
        printf("\"Heap ID\",\"Default\",\"Used blocks\",\"Used bytes\",\"Moveable\","
               "\"Free blocks\",\"Free bytes\",\"Complete\"\n");
    else
        printf("Heaps of %s (PID %lu), from the PEB: no block counts\n\n%-18s %s\n", name,
               (unsigned long)pid, "Heap ID", "Default");
    for (i = 0; i < n; i++) {
        char id[24];
        sprintf(id, "0x%08lX", (unsigned long)heaps[i]);
        if (csv) {
            nb_csv_field(id, FALSE);
            nb_csv_field(heaps[i] == def ? "Yes" : "No", FALSE);
            nb_csv_field("", FALSE);
            nb_csv_field("", FALSE);
            nb_csv_field("", FALSE);
            nb_csv_field("", FALSE);
            nb_csv_field("", FALSE);
            nb_csv_field("No", TRUE);
        } else {
            printf("%-18s %s\n", id, heaps[i] == def ? "Yes" : "");
        }
    }
    if (!csv)
        printf("\n%lu heaps\n", (unsigned long)n);
    return 0;
}

/*
 * Entry function of the "heaps" applet.
 */
int nb_applet_heaps(int argc, char **argv)
{
    struct hp_api api;
    struct nb_getopt go;
    unsigned long max = 200000, n;
    BOOL csv = FALSE, bad = FALSE;
    char name[MAX_PATH];
    HEAPLIST32 hl;
    HANDLE snap;
    DWORD pid, heaps = 0, err;
    ULONGLONG all_used = 0, all_free = 0;
    int c;

    memset(&go, 0, sizeof go);
    while ((c = nb_getopt(argc, argv, "m:c", &go)) != -1) {
        if (c == 'c')
            csv = TRUE;
        else if (c == 'm' && nb_parse_ulong(go.arg, &n) && n > 0)
            max = n;
        else
            bad = TRUE;
    }
    if (bad || argc - go.index != 1) {
        fprintf(stderr, "Usage: heaps [-m max] [-c] name|pid\n"
                        "  -m  Read at most this number of blocks of each heap.\n"
                        "  -c  Write CSV.\n");
        return 2;
    }
    api.snapshot = (hp_snap_fn)(void *)nb_proc("kernel32.dll", "CreateToolhelp32Snapshot");
    api.list_first = (hp_list_fn)(void *)nb_proc("kernel32.dll", "Heap32ListFirst");
    api.list_next = (hp_list_fn)(void *)nb_proc("kernel32.dll", "Heap32ListNext");
    api.first = (hp_first_fn)(void *)nb_proc("kernel32.dll", "Heap32First");
    api.next = (hp_next_fn)(void *)nb_proc("kernel32.dll", "Heap32Next");
    pid = hp_find(argv[go.index], name, sizeof name);
    if (pid == 0) {
        fprintf(stderr, "heaps: %s: process not found\n", argv[go.index]);
        return 1;
    }
    nb_enable_privilege("SeDebugPrivilege");
    snap = INVALID_HANDLE_VALUE;
    err = ERROR_CALL_NOT_IMPLEMENTED;
    if (api.snapshot != NULL && api.list_first != NULL && api.list_next != NULL &&
        api.first != NULL && api.next != NULL) {
        snap = api.snapshot(TH32CS_SNAPHEAPLIST, pid);
        if (snap == INVALID_HANDLE_VALUE)
            err = GetLastError();
    }
    if (snap == INVALID_HANDLE_VALUE) {
        /* No Tool Help heap list: read the heaps from the PEB. */
        if (hp_show_peb(pid, name, csv) == 0)
            return 0;
        nb_win_error("heaps", "cannot read the heaps", err);
        return 1;
    }

    if (csv)
        printf("\"Heap ID\",\"Default\",\"Used blocks\",\"Used bytes\",\"Moveable\","
               "\"Free blocks\",\"Free bytes\",\"Complete\"\n");
    else
        printf("Heaps of %s (PID %lu)\n\n%-18s %-7s %10s %16s %10s %16s\n", name,
               (unsigned long)pid, "Heap ID", "Default", "Used", "Used bytes", "Free",
               "Free bytes");
    memset(&hl, 0, sizeof hl);
    hl.dwSize = sizeof hl;
    if (api.list_first(snap, &hl)) {
        do {
            struct hp_total t;
            char id[24], a[32], b[32], u[16], f[16], m[16];

            hp_count(&api, pid, hl.th32HeapID, max, &t);
            sprintf(id, "0x%08lX", (unsigned long)hl.th32HeapID);
            sprintf(u, "%lu", (unsigned long)t.used);
            sprintf(f, "%lu", (unsigned long)t.free_count);
            sprintf(m, "%lu", (unsigned long)t.moveable);
            nb_format_u64(t.used_bytes, a, !csv);
            nb_format_u64(t.free_bytes, b, !csv);
            heaps++;
            all_used += t.used_bytes;
            all_free += t.free_bytes;
            if (csv) {
                nb_csv_field(id, FALSE);
                nb_csv_field((hl.dwFlags & HF32_DEFAULT) ? "Yes" : "No", FALSE);
                nb_csv_field(u, FALSE);
                nb_csv_field(a, FALSE);
                nb_csv_field(m, FALSE);
                nb_csv_field(f, FALSE);
                nb_csv_field(b, FALSE);
                nb_csv_field(t.partial ? "No" : "Yes", TRUE);
            } else {
                printf("%-18s %-7s %10s %16s %10s %16s%s\n", id,
                       (hl.dwFlags & HF32_DEFAULT) ? "Yes" : "", u, a, f, b,
                       t.partial ? "  (partial)" : "");
            }
            hl.dwSize = sizeof hl;
        } while (api.list_next(snap, &hl));
    }
    CloseHandle(snap);
    if (!csv) {
        char a[32], b[32];
        printf("\n%lu heaps, %s bytes used, %s bytes free\n", (unsigned long)heaps,
               nb_format_u64(all_used, a, TRUE), nb_format_u64(all_free, b, TRUE));
    }
    return 0;
}
