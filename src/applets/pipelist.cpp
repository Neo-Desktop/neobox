/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * pipelist.cpp - The "pipelist" applet. Shows the named pipes of the
 * computer.
 *
 * The functions are the same as those of PipeList.
 *
 * Usage: pipelist [text]
 *   text  Show only the pipes whose name contains this text.
 *
 * The applet reads the pipe file system with NtQueryDirectoryFile. For
 * each pipe, the end-of-file field gives the number of instances and
 * the allocation size gives the maximum number of instances (-1: no
 * limit). Named pipe servers operate on the NT family only.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbutil.h"

/* IO_STATUS_BLOCK. */
struct pl_iosb {
    union {
        LONG status;
        PVOID pointer;
    } u;
    ULONG_PTR information;
};

/* FILE_DIRECTORY_INFORMATION (class 1). */
struct pl_dirinfo {
    ULONG next;
    ULONG index;
    LARGE_INTEGER creation, last_access, last_write, change;
    LARGE_INTEGER end_of_file;
    LARGE_INTEGER allocation;
    ULONG attributes;
    ULONG name_length; /* In bytes. */
    WCHAR name[1];
};

typedef LONG(WINAPI *pl_query_fn)(HANDLE, HANDLE, PVOID, PVOID, struct pl_iosb *, PVOID, ULONG,
                                  ULONG, BOOLEAN, PVOID, BOOLEAN);

/*
 * Returns TRUE if text contains filter, ignoring case. A NULL filter
 * matches all text.
 */
static BOOL pl_match(const char *text, const char *filter)
{
    size_t n;
    if (filter == NULL)
        return TRUE;
    n = strlen(filter);
    for (; *text != '\0'; text++)
        if (_strnicmp(text, filter, n) == 0)
            return TRUE;
    return n == 0;
}

/*
 * Entry function of the "pipelist" applet.
 */
int nb_applet_pipelist(int argc, char **argv)
{
    pl_query_fn query = (pl_query_fn)(void *)nb_proc("ntdll.dll", "NtQueryDirectoryFile");
    const char *filter = argc > 1 ? argv[1] : NULL;
    HANDLE dir;
    BYTE *buf;
    const DWORD size = 64 * 1024;
    BOOLEAN first = TRUE;
    unsigned long count = 0;

    if (argc > 2) {
        fprintf(stderr, "Usage: pipelist [text]\n");
        return 2;
    }
    if (query == NULL) {
        fprintf(stderr, "pipelist: this Windows has no named pipe file system\n");
        return 1;
    }
    dir = CreateFileA("\\\\.\\pipe\\", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                      OPEN_EXISTING, 0, NULL);
    if (dir == INVALID_HANDLE_VALUE) {
        nb_win_error("pipelist", "cannot open the pipe file system", GetLastError());
        return 1;
    }
    buf = (BYTE *)nb_alloc(size);
    if (buf == NULL) {
        CloseHandle(dir);
        return 1;
    }
    printf("%-50s %9s %13s\n", "Pipe Name", "Instances", "Max Instances");
    printf("%-50s %9s %13s\n", "---------", "---------", "-------------");
    for (;;) {
        struct pl_iosb io;
        ULONG off = 0;
        LONG st;
        memset(&io, 0, sizeof io);
        st = query(dir, NULL, NULL, NULL, &io, buf, size, 1 /* FileDirectoryInformation */, FALSE,
                   NULL, first);
        first = FALSE;
        if (st < 0 || io.information == 0)
            break;
        for (;;) {
            const struct pl_dirinfo *e = (const struct pl_dirinfo *)(buf + off);
            char name[512], max[16];
            nb_wide_to_ansi(e->name, (int)(e->name_length / sizeof(WCHAR)), name, sizeof name);
            if (pl_match(name, filter)) {
                LONG m = (LONG)e->allocation.LowPart;
                if (m < 0)
                    lstrcpyA(max, "-1");
                else
                    sprintf(max, "%ld", (long)m);
                printf("%-50s %9lu %13s\n", name, (unsigned long)e->end_of_file.LowPart, max);
                count++;
            }
            if (e->next == 0 || off + e->next >= size)
                break;
            off += e->next;
        }
    }
    nb_free(buf);
    CloseHandle(dir);
    printf("\n%lu pipes.\n", count);
    return 0;
}
