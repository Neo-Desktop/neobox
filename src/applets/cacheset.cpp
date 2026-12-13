/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * cacheset.cpp - The "cacheset" applet. Shows and sets the size of the
 * working set of the file system cache.
 *
 * The functions are the same as those of CacheSet.
 *
 * Usage: cacheset [-c | min-kb max-kb]
 *   -c       Clear the working set of the cache.
 *   min-kb   The minimum working set in KB.
 *   max-kb   The maximum working set in KB.
 *
 * Without arguments, the applet shows the current values. The data
 * comes from NtQuerySystemInformation (SystemFileCacheInformation).
 * To change the values, the applet uses SetSystemFileCacheSize
 * (Windows Server 2003 SP1, Windows Vista and later). The applet must
 * run as an administrator to change the values.
 */
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbutil.h"

#define CS_FILE_CACHE_INFO 21 /* SystemFileCacheInformation */

/* SYSTEM_FILECACHE_INFORMATION. */
struct cs_info {
    SIZE_T current;
    SIZE_T peak;
    ULONG faults;
    SIZE_T min_ws;
    SIZE_T max_ws;
    SIZE_T transition_size;
    SIZE_T peak_transition_size;
    ULONG transition_repurpose;
    ULONG flags;
};

typedef LONG(WINAPI *cs_query_fn)(ULONG, void *, ULONG, ULONG *);
typedef BOOL(WINAPI *cs_set_fn)(SIZE_T, SIZE_T, DWORD);
typedef BOOL(WINAPI *cs_get_fn)(SIZE_T *, SIZE_T *, DWORD *);

/*
 * Writes one line "label: value KB" with a number of bytes.
 */
static void cs_kb(const char *label, ULONGLONG bytes)
{
    char buf[32];
    printf("%-14s %s KB\n", label, nb_format_u64(bytes / 1024, buf, TRUE));
}

/*
 * Writes the current values of the file cache. Returns 0, or 1 if
 * Windows does not give them.
 */
static int cs_show(void)
{
    cs_query_fn query = (cs_query_fn)(void *)nb_proc("ntdll.dll", "NtQuerySystemInformation");
    cs_get_fn get = (cs_get_fn)(void *)nb_proc("kernel32.dll", "GetSystemFileCacheSize");
    struct cs_info info;
    SIZE_T lo = 0, hi = 0;
    DWORD flags = 0;
    ULONG got = 0;

    memset(&info, 0, sizeof info);
    /* Windows before XP has only the first five fields. */
    if (query == NULL || (query(CS_FILE_CACHE_INFO, &info, sizeof info, &got) < 0 &&
                          query(CS_FILE_CACHE_INFO, &info, (ULONG)offsetof(struct cs_info,
                                                                           transition_size),
                                &got) < 0)) {
        fprintf(stderr, "cacheset: Windows does not give the file cache data\n");
        return 1;
    }
    cs_kb("Current size:", info.current);
    cs_kb("Peak size:", info.peak);
    /* GetSystemFileCacheSize gives bytes. The NT structure gives pages. */
    if (get != NULL && get(&lo, &hi, &flags)) {
        cs_kb("Minimum size:", lo);
        cs_kb("Maximum size:", hi);
    } else {
        cs_kb("Minimum size:", (ULONGLONG)info.min_ws * 4096);
        cs_kb("Maximum size:", (ULONGLONG)info.max_ws * 4096);
    }
    return 0;
}

/*
 * Writes the usage text.
 */
static void cs_usage(void)
{
    fprintf(stderr, "Usage: cacheset [-c | min-kb max-kb]\n"
                    "  -c       Clear the working set of the cache.\n"
                    "  min-kb   The minimum working set in KB.\n"
                    "  max-kb   The maximum working set in KB.\n");
}

/*
 * Entry function of the "cacheset" applet.
 */
int nb_applet_cacheset(int argc, char **argv)
{
    cs_set_fn set = (cs_set_fn)(void *)nb_proc("kernel32.dll", "SetSystemFileCacheSize");
    unsigned long lo = 0, hi = 0;
    BOOL ok;

    if (argc == 1)
        return cs_show();
    if (argc == 2 && (lstrcmpiA(argv[1], "-c") == 0 || lstrcmpiA(argv[1], "/c") == 0)) {
        if (set == NULL) {
            fprintf(stderr, "cacheset: this version of Windows cannot change the file cache\n");
            return 1;
        }
        nb_enable_privilege("SeIncreaseQuotaPrivilege");
        ok = set((SIZE_T)-1, (SIZE_T)-1, 0);
        if (!ok) {
            nb_win_error("cacheset", "cannot clear the file cache", GetLastError());
            return 1;
        }
        printf("The working set of the file cache is clear.\n");
        return cs_show();
    }
    if (argc != 3 || !nb_parse_ulong(argv[1], &lo) || !nb_parse_ulong(argv[2], &hi) || lo > hi) {
        cs_usage();
        return 2;
    }
    if (set == NULL) {
        fprintf(stderr, "cacheset: this version of Windows cannot change the file cache\n");
        return 1;
    }
    nb_enable_privilege("SeIncreaseQuotaPrivilege");
    if (!set((SIZE_T)lo * 1024, (SIZE_T)hi * 1024, 0)) {
        nb_win_error("cacheset", "cannot set the file cache size", GetLastError());
        return 1;
    }
    printf("The new size of the file cache is set.\n");
    return cs_show();
}
