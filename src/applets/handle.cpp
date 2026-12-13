/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * handle.cpp - The "handle" applet. Shows the open handles of
 * processes, for example to find the process that holds a file open.
 *
 * The functions are the same as those of Handle.
 *
 * Usage: handle [-a] [-s] [-p name | pid] [text]
 *   -a    Show all handle types. Without -a, only files and directories.
 *   -s    Show the number of handles of each type.
 *   -p    Show only the handles of these processes.
 *   text  Show only handles whose name has this text (case ignored).
 *
 * The applet needs no driver. It reads the handle table with
 * NtQuerySystemInformation (SystemExtendedHandleInformation on XP and
 * later, SystemHandleInformation on NT 3.51 and 4.0), copies each
 * handle into its own process with DuplicateHandle and asks its type
 * and name with NtQueryObject. A name query of some pipe handles can
 * wait for ever, thus the applet asks file names in a worker thread
 * with a time limit. Run it as administrator to see all processes.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbproc.h"
#include "../lib/nbutil.h"

#define HD_INFO_LENGTH_MISMATCH ((LONG)0xC0000004L)
#define HD_CLASS_HANDLES 16
#define HD_CLASS_HANDLES_EX 64
#define HD_OBJ_NAME 1
#define HD_OBJ_TYPE 2
#define HD_NAME_TIMEOUT 200 /* Milliseconds for one file name query. */
#define HD_MAX_TYPES 256

/* A counted UTF-16 string (UNICODE_STRING). */
struct hd_ustr {
    USHORT length;        /* Bytes, without the NUL. */
    USHORT max_length;    /* Bytes of the buffer. */
    WCHAR *buffer;        /* The characters. */
};

/* One handle in the system handle table. */
struct hd_entry {
    ULONG_PTR pid;        /* Owner process. */
    ULONG_PTR value;      /* Handle value in the owner process. */
    USHORT type;          /* Object type index. */
    ULONG access;         /* Granted access. */
};

typedef LONG(WINAPI *hd_nqsi_fn)(ULONG, PVOID, ULONG, PULONG);
typedef LONG(WINAPI *hd_nqo_fn)(HANDLE, ULONG, PVOID, ULONG, PULONG);

/* The worker thread that asks file names. */
struct hd_worker {
    HANDLE thread;        /* The thread, or NULL. */
    HANDLE start;         /* Set by the main thread: a query waits. */
    HANDLE done;          /* Set by the worker: the query is complete. */
    HANDLE handle;        /* The handle to query. */
    BYTE buf[8192];       /* The result (OBJECT_NAME_INFORMATION). */
    LONG status;          /* Result code of NtQueryObject. */
};

/* Options and state of the applet. */
struct hd_opts {
    BOOL all;             /* -a */
    BOOL summary;         /* -s */
    const char *process;  /* -p */
    const char *text;     /* Name filter, or NULL. */
    hd_nqo_fn nqo;        /* NtQueryObject. */
    struct hd_worker w;   /* Name query worker. */
    char *types[HD_MAX_TYPES];          /* Type names by index. */
    unsigned long counts[HD_MAX_TYPES]; /* Handles by type, for -s. */
    char dos[26][MAX_PATH];             /* NT device name of each drive. */
};

static struct hd_opts g;

/*
 * Writes the usage text to standard error.
 */
static void hd_usage(void)
{
    fprintf(stderr, "Usage: handle [-a] [-s] [-p name | pid] [text]\n"
                    "  -a  Show all handle types (default: files only).\n"
                    "  -s  Show the number of handles of each type.\n"
                    "  -p  Show only the handles of these processes.\n");
}

/*
 * The worker thread. It waits for a query, asks the object name and
 * signals the result. arg is the hd_worker.
 */
static DWORD WINAPI hd_worker_main(LPVOID arg)
{
    struct hd_worker *w = (struct hd_worker *)arg;
    ULONG ret;

    for (;;) {
        if (WaitForSingleObject(w->start, INFINITE) != WAIT_OBJECT_0)
            return 0;
        w->status = g.nqo(w->handle, HD_OBJ_NAME, w->buf, sizeof w->buf - 2, &ret);
        SetEvent(w->done);
    }
}

/*
 * Starts the worker thread. Returns FALSE if it cannot.
 */
static BOOL hd_worker_start(struct hd_worker *w)
{
    DWORD tid;

    w->thread = CreateThread(NULL, 0, hd_worker_main, w, 0, &tid);
    return w->thread != NULL;
}

/*
 * Converts a counted UTF-16 string into ANSI text in out (size bytes).
 */
static void hd_ustr_to_ansi(const struct hd_ustr *u, char *out, int size)
{
    if (u->buffer == NULL || u->length == 0) {
        out[0] = '\0';
        return;
    }
    nb_wide_to_ansi(u->buffer, u->length / 2, out, size);
}

/*
 * Asks the name of a handle in this process. For file handles, the
 * worker thread asks, with a time limit. Writes the name into out
 * (size bytes); out is empty if the object has no name.
 */
static void hd_object_name(HANDLE h, BOOL is_file, char *out, int size)
{
    struct hd_worker *w = &g.w;

    out[0] = '\0';
    if (!is_file) {
        static BYTE buf[8192];
        ULONG ret;
        if (g.nqo(h, HD_OBJ_NAME, buf, sizeof buf - 2, &ret) >= 0)
            hd_ustr_to_ansi((const struct hd_ustr *)(void *)buf, out, size);
        return;
    }
    if (w->thread == NULL && !hd_worker_start(w))
        return;
    w->handle = h;
    ResetEvent(w->done);
    SetEvent(w->start);
    if (WaitForSingleObject(w->done, HD_NAME_TIMEOUT) != WAIT_OBJECT_0) {
        /* The query hangs (a synchronous pipe): replace the worker. */
        TerminateThread(w->thread, 1);
        CloseHandle(w->thread);
        w->thread = NULL;
        ResetEvent(w->start);
        lstrcpynA(out, "(no name: the query does not end)", size);
        return;
    }
    if (w->status >= 0)
        hd_ustr_to_ansi((const struct hd_ustr *)(void *)w->buf, out, size);
}

/*
 * Returns the type name of a handle in this process, and keeps it by
 * type index.
 */
static const char *hd_type_name(HANDLE h, USHORT index)
{
    static BYTE buf[4096];
    char name[64];
    ULONG ret;

    if (index < HD_MAX_TYPES && g.types[index] != NULL)
        return g.types[index];
    if (g.nqo(h, HD_OBJ_TYPE, buf, sizeof buf - 2, &ret) < 0)
        return "?";
    hd_ustr_to_ansi((const struct hd_ustr *)(void *)buf, name, sizeof name);
    if (index >= HD_MAX_TYPES)
        return "?";
    g.types[index] = (char *)nb_alloc(strlen(name) + 1);
    if (g.types[index] == NULL)
        return "?";
    strcpy(g.types[index], name);
    return g.types[index];
}

/*
 * Reads the NT device name of each drive letter, so that
 * "\Device\HarddiskVolume3\x" shows as "C:\x".
 */
static void hd_load_drives(void)
{
    char drive[3] = "A:";
    int i;

    for (i = 0; i < 26; i++) {
        drive[0] = (char)('A' + i);
        if (QueryDosDeviceA(drive, g.dos[i], MAX_PATH) == 0)
            g.dos[i][0] = '\0';
    }
}

/*
 * Converts an NT path into a DOS path in place, if a drive letter has
 * its device.
 */
static void hd_dos_path(char *path, size_t size)
{
    int i;

    for (i = 0; i < 26; i++) {
        size_t n = strlen(g.dos[i]);
        if (n == 0 || _strnicmp(path, g.dos[i], n) != 0 ||
            (path[n] != '\\' && path[n] != '\0'))
            continue;
        if (strlen(path) - n + 3 < size) {
            memmove(path + 2, path + n, strlen(path + n) + 1);
            path[0] = (char)('A' + i);
            path[1] = ':';
        }
        return;
    }
}

/*
 * Reads the system handle table into a new array of entries. Returns
 * the number of entries, or -1 with the status in *status.
 */
static long hd_snapshot(struct hd_entry **out, LONG *status)
{
    hd_nqsi_fn nqsi = (hd_nqsi_fn)(void *)nb_proc("ntdll.dll", "NtQuerySystemInformation");
    ULONG size = 1 << 20, ret;
    BYTE *buf = NULL;
    BOOL ex = nb_nt_at_least(5, 1);
    struct hd_entry *e;
    ULONG_PTR count, i;

    *out = NULL;
    if (nqsi == NULL) {
        *status = -1;
        return -1;
    }
    for (;;) {
        buf = (BYTE *)nb_alloc(size);
        if (buf == NULL) {
            *status = -1;
            return -1;
        }
        *status = nqsi(ex ? HD_CLASS_HANDLES_EX : HD_CLASS_HANDLES, buf, size, &ret);
        if (*status != HD_INFO_LENGTH_MISMATCH)
            break;
        nb_free(buf);
        if (size >= (1UL << 28)) {
            *status = -1;
            return -1;
        }
        size *= 2;
    }
    if (*status < 0) {
        nb_free(buf);
        return -1;
    }
    if (ex) {
        /* Count, reserved, then entries: object, pid, handle value,
         * access, back trace index, type index, attributes, reserved. */
        const size_t stride = sizeof(void *) * 3 + 16;
        memcpy(&count, buf, sizeof count);
        e = (struct hd_entry *)nb_alloc((count + 1) * sizeof *e);
        for (i = 0; e != NULL && i < count; i++) {
            const BYTE *p = buf + sizeof(ULONG_PTR) * 2 + i * stride;
            USHORT type;
            memcpy(&e[i].pid, p + sizeof(void *), sizeof(ULONG_PTR));
            memcpy(&e[i].value, p + sizeof(void *) * 2, sizeof(ULONG_PTR));
            memcpy(&e[i].access, p + sizeof(void *) * 3, 4);
            memcpy(&type, p + sizeof(void *) * 3 + 6, 2);
            e[i].type = type;
        }
    } else {
        /* Count (ULONG, padded to a pointer), then entries: pid (16
         * bits), back trace, type (8 bits), attributes, handle (16
         * bits), object, access. */
        const size_t stride = 8 + sizeof(void *) + 4 + (sizeof(void *) == 8 ? 4 : 0);
        ULONG n;
        memcpy(&n, buf, 4);
        count = n;
        e = (struct hd_entry *)nb_alloc((count + 1) * sizeof *e);
        for (i = 0; e != NULL && i < count; i++) {
            const BYTE *p = buf + sizeof(void *) + i * stride;
            USHORT pid, value;
            memcpy(&pid, p, 2);
            memcpy(&value, p + 6, 2);
            e[i].pid = pid;
            e[i].value = value;
            e[i].type = p[4];
            memcpy(&e[i].access, p + 8 + sizeof(void *), 4);
        }
    }
    nb_free(buf);
    if (e == NULL) {
        *status = -1;
        return -1;
    }
    *out = e;
    return (long)count;
}

/*
 * Entry function of the "handle" applet.
 */
int nb_applet_handle(int argc, char **argv)
{
    struct nb_proclist pl;
    struct nb_getopt st;
    struct hd_entry *e;
    DWORD self = GetCurrentProcessId();
    DWORD cur_pid = (DWORD)-1;
    HANDLE cur_proc = NULL;
    unsigned long shown = 0;
    long n, i;
    LONG status;
    int c;

    memset(&g, 0, sizeof g);
    memset(&st, 0, sizeof st);
    while ((c = nb_getopt(argc, argv, "asp:", &st)) != -1) {
        switch (c) {
        case 'a': g.all = TRUE; break;
        case 's': g.summary = TRUE; break;
        case 'p': g.process = st.arg; break;
        default:
            hd_usage();
            return 2;
        }
    }
    if (st.index < argc)
        g.text = argv[st.index];
    if (st.index + 1 < argc) {
        hd_usage();
        return 2;
    }
    g.nqo = (hd_nqo_fn)(void *)nb_proc("ntdll.dll", "NtQueryObject");
    if (g.nqo == NULL) {
        fprintf(stderr, "handle: this Windows does not have NtQueryObject\n");
        return 1;
    }
    nb_enable_privilege("SeDebugPrivilege");
    memset(&pl, 0, sizeof pl);
    if (nb_proc_snapshot(&pl, FALSE) != 0) {
        fprintf(stderr, "handle: cannot read the process list\n");
        return 1;
    }
    n = hd_snapshot(&e, &status);
    if (n < 0) {
        fprintf(stderr, "handle: cannot read the handle table (status 0x%08lX)\n",
                (unsigned long)status);
        nb_proc_free(&pl);
        return 1;
    }
    hd_load_drives();
    g.w.start = CreateEventA(NULL, FALSE, FALSE, NULL);
    g.w.done = CreateEventA(NULL, TRUE, FALSE, NULL);

    for (i = 0; i < n; i++) {
        const struct nb_proc *owner = NULL;
        char name[MAX_PATH * 2], pname[MAX_PATH];
        const char *type;
        HANDLE dup = NULL;
        DWORD k;

        for (k = 0; k < pl.count; k++)
            if (pl.procs[k].pid == (DWORD)e[i].pid) {
                owner = &pl.procs[k];
                break;
            }
        if (owner == NULL || (DWORD)e[i].pid == self)
            continue;
        if (g.process != NULL && !nb_proc_match(owner, g.process, FALSE))
            continue;
        if ((DWORD)e[i].pid != cur_pid) {
            if (cur_proc != NULL)
                CloseHandle(cur_proc);
            cur_pid = (DWORD)e[i].pid;
            cur_proc = OpenProcess(PROCESS_DUP_HANDLE, FALSE, cur_pid);
        }
        if (cur_proc == NULL ||
            !DuplicateHandle(cur_proc, (HANDLE)e[i].value, GetCurrentProcess(), &dup, 0,
                             FALSE, DUPLICATE_SAME_ACCESS))
            continue;
        type = hd_type_name(dup, e[i].type);
        if (!g.all && strcmp(type, "File") != 0) {
            CloseHandle(dup);
            continue;
        }
        hd_object_name(dup, strcmp(type, "File") == 0, name, sizeof name);
        CloseHandle(dup);
        if (strcmp(type, "File") == 0)
            hd_dos_path(name, sizeof name);
        if (!g.all && name[0] == '\0')
            continue;
        if (g.text != NULL && (name[0] == '\0' || !strstr(name, g.text))) {
            /* Case-insensitive search: compare with lowercase copies. */
            char a[MAX_PATH * 2], b[256];
            lstrcpynA(a, name, sizeof a);
            lstrcpynA(b, g.text, sizeof b);
            CharLowerA(a);
            CharLowerA(b);
            if (strstr(a, b) == NULL)
                continue;
        }
        if (e[i].type < HD_MAX_TYPES)
            g.counts[e[i].type]++;
        shown++;
        if (g.summary)
            continue;
        nb_proc_display_name(owner, pname, sizeof pname);
        printf("%-24s pid: %-6lu type: %-12s %6lX: %s\n", pname, (unsigned long)e[i].pid,
               type, (unsigned long)e[i].value, name);
    }
    if (cur_proc != NULL)
        CloseHandle(cur_proc);
    if (g.w.thread != NULL)
        TerminateThread(g.w.thread, 0);
    if (g.summary) {
        for (i = 0; i < HD_MAX_TYPES; i++)
            if (g.counts[i] > 0)
                printf("%-24s: %lu\n", g.types[i] ? g.types[i] : "?", g.counts[i]);
        printf("Total handles: %lu\n", shown);
    } else if (shown == 0) {
        printf("No matching handles found.\n");
    }
    for (i = 0; i < HD_MAX_TYPES; i++)
        nb_free(g.types[i]);
    nb_free(e);
    nb_proc_free(&pl);
    return 0;
}
