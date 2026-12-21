/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * nbproc.h - A snapshot of the processes and threads of the computer.
 *
 * On the NT family, the snapshot comes from NtQuerySystemInformation.
 * This function is in all NT versions, from NT 3.1 to Windows 11, and
 * gives times, memory and handle counts.
 *
 * On Windows 9x, the snapshot comes from the Toolhelp32 functions.
 * They give names, IDs, priorities and thread counts. They do not give
 * times, memory or handle counts.
 */
#ifndef NEOBOX_NBPROC_H
#define NEOBOX_NBPROC_H

#include <windows.h>

/* Data for one thread. */
struct nb_thread {
    DWORD tid;          /* Thread ID. */
    LONG pri;           /* Current priority. */
    LONG base_pri;      /* Base priority. */
    ULONG cswitch;      /* Number of context switches (NT only). */
    ULONG state;        /* Thread state (NT only). */
    ULONG wait_reason;  /* Wait reason (NT only). */
    ULONGLONG kernel;   /* Kernel time in 100 ns (NT only). */
    ULONGLONG user;     /* User time in 100 ns (NT only). */
    ULONGLONG create;   /* Creation time in 100 ns since 1601 (NT only). */
};

/* Data for one process. */
struct nb_proc {
    DWORD pid;               /* Process ID. */
    DWORD ppid;              /* Parent process ID. */
    char name[MAX_PATH];     /* Image name, for example "notepad.exe". */
    LONG pri;                /* Base priority. */
    DWORD nthreads;          /* Number of threads. */
    DWORD handles;           /* Number of handles (NT only). */
    ULONGLONG kernel;        /* Kernel time in 100 ns (NT only). */
    ULONGLONG user;          /* User time in 100 ns (NT only). */
    ULONGLONG create;        /* Creation time in 100 ns since 1601. */
    ULONGLONG virt;          /* Virtual size in bytes. */
    ULONGLONG peak_virt;     /* Peak virtual size in bytes. */
    ULONGLONG ws;            /* Working set in bytes. */
    ULONGLONG peak_ws;       /* Peak working set in bytes. */
    ULONGLONG priv;          /* Private bytes. */
    ULONGLONG peak_priv;     /* Peak private bytes. */
    ULONGLONG paged;         /* Paged pool in bytes. */
    ULONGLONG nonpaged;      /* Nonpaged pool in bytes. */
    ULONG faults;            /* Page faults. */
    struct nb_thread *threads; /* Threads, if the snapshot has them. */
    DWORD thread_count;      /* Number of entries in threads. */
};

/* A snapshot. */
struct nb_proclist {
    struct nb_proc *procs; /* The processes. */
    DWORD count;           /* Number of processes. */
    BOOL detailed;         /* TRUE if times, memory and handles are known. */
};

/*
 * Makes a snapshot of all processes. If want_threads is TRUE, the
 * snapshot also has the threads of each process. Returns 0 if the
 * snapshot is correct, else a Windows error code.
 */
DWORD nb_proc_snapshot(struct nb_proclist *pl, BOOL want_threads);

/*
 * Releases the memory of a snapshot.
 */
void nb_proc_free(struct nb_proclist *pl);

/*
 * Returns TRUE if the process agrees with the pattern. The pattern is a
 * process ID or a name. A name agrees if it is the same as the image
 * name, with or without ".exe". If exact is FALSE, a name also agrees
 * if the image name starts with it. The comparison ignores case.
 */
BOOL nb_proc_match(const struct nb_proc *p, const char *pattern, BOOL exact);

/*
 * Writes the image name without ".exe" into buf. size is the size of
 * buf. Process 0 has the name "Idle".
 */
void nb_proc_display_name(const struct nb_proc *p, char *buf, size_t size);

/*
 * Finds the full path of the program of the process pid. Uses
 * QueryFullProcessImageNameA (Vista and later), GetModuleFileNameExA
 * (NT 4.0 and later) or Toolhelp32 (Windows 9x and 2000 and later).
 * Returns FALSE if the path is not known.
 */
BOOL nb_proc_image_path(DWORD pid, char *path, DWORD size);

#endif /* NEOBOX_NBPROC_H */
