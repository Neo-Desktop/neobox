/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * rammap.cpp - The "rammap" applet. Shows how Windows uses the physical
 * memory, and empties memory lists.
 *
 * The functions are the same as those of the summary and the "Empty"
 * commands of RAMMap.
 *
 * Usage: rammap [-e workingsets | standby | modified]
 *   -e workingsets  Remove the pages of all working sets.
 *   -e standby      Release the standby list.
 *   -e modified     Write the modified list to the disk.
 *
 * The totals come from GlobalMemoryStatus and GetPerformanceInfo
 * (psapi.dll). On Windows Vista and later, the applet also shows the
 * page lists (zeroed, free, modified, standby by priority) from
 * NtQuerySystemInformation. The -e commands need Windows Vista or later
 * and must run as an administrator.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbutil.h"

#define RM_MEMORY_LIST_INFO 80 /* SystemMemoryListInformation */

/* SYSTEM_MEMORY_LIST_INFORMATION. All counts are in pages. */
struct rm_lists {
    ULONG_PTR zeroed;
    ULONG_PTR free_pages;
    ULONG_PTR modified;
    ULONG_PTR modified_no_write;
    ULONG_PTR bad;
    ULONG_PTR standby[8];
    ULONG_PTR repurposed[8];
    ULONG_PTR modified_pagefile;
};

/* PERFORMANCE_INFORMATION. */
struct rm_perf {
    DWORD size;
    SIZE_T commit_total, commit_limit, commit_peak;
    SIZE_T physical_total, physical_available, system_cache;
    SIZE_T kernel_total, kernel_paged, kernel_nonpaged;
    SIZE_T page_size;
    DWORD handles, processes, threads;
};

/* MEMORYSTATUSEX. */
struct rm_status_ex {
    DWORD length;
    DWORD load;
    ULONGLONG total_phys, avail_phys, total_pagefile, avail_pagefile;
    ULONGLONG total_virtual, avail_virtual, avail_ext_virtual;
};

typedef LONG(WINAPI *rm_query_fn)(ULONG, void *, ULONG, ULONG *);
typedef LONG(WINAPI *rm_set_fn)(ULONG, void *, ULONG);
typedef BOOL(WINAPI *rm_perf_fn)(struct rm_perf *, DWORD);
typedef BOOL(WINAPI *rm_status_fn)(struct rm_status_ex *);

/*
 * Writes one line "label: N MB" for a number of bytes.
 */
static void rm_line(const char *label, ULONGLONG bytes)
{
    char buf[32];
    printf("    %-22s %12s MB\n", label, nb_format_u64(bytes / (1024 * 1024), buf, TRUE));
}

/*
 * Runs one empty command (MEMORY_LIST_COMMAND) through
 * NtSetSystemInformation. Returns the exit code.
 */
static int rm_empty(const char *what)
{
    rm_set_fn set = (rm_set_fn)(void *)nb_proc("ntdll.dll", "NtSetSystemInformation");
    ULONG cmd;
    LONG rc;

    if (lstrcmpiA(what, "workingsets") == 0)
        cmd = 2; /* MemoryEmptyWorkingSets */
    else if (lstrcmpiA(what, "modified") == 0)
        cmd = 3; /* MemoryFlushModifiedList */
    else if (lstrcmpiA(what, "standby") == 0)
        cmd = 4; /* MemoryPurgeStandbyList */
    else {
        fprintf(stderr, "rammap: unknown list %s. Use workingsets, standby or modified.\n", what);
        return 2;
    }
    if (set == NULL || !nb_nt_at_least(6, 0)) {
        fprintf(stderr, "rammap: this version of Windows cannot empty memory lists\n");
        return 1;
    }
    nb_enable_privilege("SeProfileSingleProcessPrivilege");
    nb_enable_privilege("SeIncreaseQuotaPrivilege");
    rc = set(RM_MEMORY_LIST_INFO, &cmd, sizeof cmd);
    if (rc < 0) {
        fprintf(stderr, "rammap: Windows refused the command (status 0x%08lX). Run as an "
                        "administrator.\n",
                (unsigned long)rc);
        return 1;
    }
    printf("Done: %s.\n", what);
    return 0;
}

/*
 * Entry function of the "rammap" applet.
 */
int nb_applet_rammap(int argc, char **argv)
{
    rm_query_fn query = (rm_query_fn)(void *)nb_proc("ntdll.dll", "NtQuerySystemInformation");
    rm_perf_fn perf_fn = (rm_perf_fn)(void *)nb_proc("psapi.dll", "GetPerformanceInfo");
    rm_status_fn status_fn = (rm_status_fn)(void *)nb_proc("kernel32.dll", "GlobalMemoryStatusEx");
    struct rm_status_ex ms;
    struct rm_perf perf;
    struct rm_lists lists;
    ULONGLONG page = 4096;
    ULONG got = 0;

    if (argc == 3 && (argv[1][0] == '-' || argv[1][0] == '/') && (argv[1][1] | 0x20) == 'e' &&
        argv[1][2] == '\0')
        return rm_empty(argv[2]);
    if (argc != 1) {
        fprintf(stderr, "Usage: rammap [-e workingsets | standby | modified]\n"
                        "  -e workingsets  Remove the pages of all working sets.\n"
                        "  -e standby      Release the standby list.\n"
                        "  -e modified     Write the modified list to the disk.\n");
        return 2;
    }
    memset(&ms, 0, sizeof ms);
    ms.length = sizeof ms;
    if (status_fn == NULL || !status_fn(&ms)) {
        MEMORYSTATUS old;
        memset(&old, 0, sizeof old);
        old.dwLength = sizeof old;
        GlobalMemoryStatus(&old);
        ms.load = old.dwMemoryLoad;
        ms.total_phys = old.dwTotalPhys;
        ms.avail_phys = old.dwAvailPhys;
        ms.total_pagefile = old.dwTotalPageFile;
        ms.avail_pagefile = old.dwAvailPageFile;
    }
    printf("Physical memory (load %lu%%)\n", (unsigned long)ms.load);
    rm_line("Total", ms.total_phys);
    rm_line("In use", ms.total_phys - ms.avail_phys);
    rm_line("Available", ms.avail_phys);
    printf("Commit\n");
    rm_line("Limit", ms.total_pagefile);
    rm_line("In use", ms.total_pagefile - ms.avail_pagefile);
    memset(&perf, 0, sizeof perf);
    perf.size = sizeof perf;
    if (perf_fn != NULL && perf_fn(&perf, sizeof perf)) {
        page = perf.page_size != 0 ? perf.page_size : 4096;
        rm_line("Peak", (ULONGLONG)perf.commit_peak * page);
        printf("Kernel\n");
        rm_line("Paged pool", (ULONGLONG)perf.kernel_paged * page);
        rm_line("Nonpaged pool", (ULONGLONG)perf.kernel_nonpaged * page);
        rm_line("System cache", (ULONGLONG)perf.system_cache * page);
    }
    memset(&lists, 0, sizeof lists);
    if (query != NULL && nb_nt_at_least(6, 0) &&
        query(RM_MEMORY_LIST_INFO, &lists, sizeof lists, &got) >= 0) {
        ULONGLONG standby = 0;
        int i;
        for (i = 0; i < 8; i++)
            standby += lists.standby[i];
        printf("Page lists\n");
        rm_line("Zeroed", lists.zeroed * page);
        rm_line("Free", lists.free_pages * page);
        rm_line("Modified", lists.modified * page);
        rm_line("Modified no-write", lists.modified_no_write * page);
        rm_line("Standby", standby * page);
        for (i = 7; i >= 0; i--) {
            char label[32];
            wsprintfA(label, "  Priority %d", i);
            rm_line(label, (ULONGLONG)lists.standby[i] * page);
        }
        rm_line("Bad", lists.bad * page);
    }
    return 0;
}
