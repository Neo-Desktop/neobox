/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * top.cpp - The "top" applet. Shows a live view of the processes in
 * the console, sorted by processor use, as top does on Linux.
 *
 * Usage: top [-d seconds] [-n count] [-o key] [-p pid,...] [-b]
 *   -d  Wait this number of seconds between the updates. The default
 *       is 2.
 *   -n  Stop after this number of updates. The default is until q or
 *       CTRL+C.
 *   -o  Sort by: cpu (the default), mem, pid, name or time.
 *   -p  Show only these process IDs.
 *   -b  Batch mode: do not clear the screen, and show all processes.
 *
 * Keys in the live view: q quits, c, m, p, n and t change the sort
 * key, and SPACE updates now.
 *
 * On Windows 9x, the processor time of each process is not available,
 * so the CPU column stays empty.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbproc.h"
#include "../lib/nbutil.h"

#define TP_MAX_PIDS 32

/* The sort keys. */
enum tp_sort { TP_CPU, TP_MEM, TP_PID, TP_NAME, TP_TIME };

/* One row of the view. */
struct tp_row {
    const struct nb_proc *p;
    long cpu; /* Tenths of a percent of all processors. */
};

/* The settings and the previous snapshot. */
static struct {
    enum tp_sort sort;
    BOOL batch;
    DWORD pids[TP_MAX_PIDS];
    int npids;
    struct nb_proclist prev;
    BOOL have_prev;
    ULONGLONG prev_time;
    int ncpu;
} tp;

static volatile LONG tp_stop;

/*
 * Console control handler. CTRL+C stops the view.
 */
static BOOL WINAPI tp_ctrl(DWORD type)
{
    if (type == CTRL_C_EVENT || type == CTRL_BREAK_EVENT) {
        tp_stop = 1;
        return TRUE;
    }
    return FALSE;
}

/*
 * Compares two rows by the current sort key, for qsort.
 */
static int tp_cmp(const void *a, const void *b)
{
    const struct tp_row *x = (const struct tp_row *)a, *y = (const struct tp_row *)b;
    ULONGLONG tx, ty;

    switch (tp.sort) {
    case TP_MEM:
        return x->p->ws > y->p->ws ? -1 : (x->p->ws < y->p->ws ? 1 : 0);
    case TP_PID:
        return x->p->pid < y->p->pid ? -1 : (x->p->pid > y->p->pid ? 1 : 0);
    case TP_NAME:
        return lstrcmpiA(x->p->name, y->p->name);
    case TP_TIME:
        tx = x->p->kernel + x->p->user;
        ty = y->p->kernel + y->p->user;
        return tx > ty ? -1 : (tx < ty ? 1 : 0);
    default:
        if (x->cpu != y->cpu)
            return x->cpu > y->cpu ? -1 : 1;
        return x->p->ws > y->p->ws ? -1 : (x->p->ws < y->p->ws ? 1 : 0);
    }
}

/*
 * Returns the processor time of the process pid in the previous
 * snapshot, or (ULONGLONG)-1 if it was not there.
 */
static ULONGLONG tp_prev_time(DWORD pid, ULONGLONG create)
{
    DWORD i;

    for (i = 0; tp.have_prev && i < tp.prev.count; i++)
        if (tp.prev.procs[i].pid == pid && tp.prev.procs[i].create == create)
            return tp.prev.procs[i].kernel + tp.prev.procs[i].user;
    return (ULONGLONG)-1;
}

/*
 * Returns TRUE if the process pid is in the -p list (or there is no
 * list).
 */
static BOOL tp_wanted(DWORD pid)
{
    int i;

    if (tp.npids == 0)
        return TRUE;
    for (i = 0; i < tp.npids; i++)
        if (tp.pids[i] == pid)
            return TRUE;
    return FALSE;
}

/*
 * Clears the console screen. Returns the number of lines in the
 * window, or 0 if the output is not a console.
 */
static int tp_clear(void)
{
    HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
    CONSOLE_SCREEN_BUFFER_INFO info;
    COORD home = {0, 0};
    DWORD done;

    if (!GetConsoleScreenBufferInfo(out, &info))
        return 0;
    FillConsoleOutputCharacterA(out, ' ', (DWORD)info.dwSize.X * (DWORD)info.dwSize.Y, home,
                                &done);
    SetConsoleCursorPosition(out, home);
    return info.srWindow.Bottom - info.srWindow.Top + 1;
}

/*
 * Takes a snapshot and writes one view. Returns FALSE if the snapshot
 * fails.
 */
static BOOL tp_view(void)
{
    struct nb_proclist pl;
    struct tp_row *rows;
    ULONGLONG now = nb_now(), span, total_cpu = 0;
    MEMORYSTATUS ms;
    DWORD i;
    int n = 0, lines = 0, k, nthreads = 0;
    char up[32], t[32], a[32];

    if (nb_proc_snapshot(&pl, FALSE) != 0)
        return FALSE;
    rows = (struct tp_row *)nb_alloc((pl.count + 1) * sizeof *rows);
    if (rows == NULL) {
        nb_proc_free(&pl);
        return FALSE;
    }
    span = tp.have_prev ? now - tp.prev_time : 0;
    for (i = 0; i < pl.count; i++) {
        ULONGLONG before;
        nthreads += (int)pl.procs[i].nthreads;
        if (!tp_wanted(pl.procs[i].pid))
            continue;
        rows[n].p = &pl.procs[i];
        rows[n].cpu = -1;
        before = tp_prev_time(pl.procs[i].pid, pl.procs[i].create);
        if (pl.detailed && span > 0 && before != (ULONGLONG)-1) {
            ULONGLONG used = pl.procs[i].kernel + pl.procs[i].user - before;
            rows[n].cpu = (long)(used * 1000 / span / (ULONGLONG)tp.ncpu);
            if (pl.procs[i].pid != 0)
                total_cpu += (ULONGLONG)rows[n].cpu;
        }
        n++;
    }
    qsort(rows, (size_t)n, sizeof *rows, tp_cmp);

    if (!tp.batch)
        lines = tp_clear();
    ms.dwLength = sizeof ms;
    GlobalMemoryStatus(&ms);
    nb_format_span(nb_uptime_ms() * 10000ULL, up);
    printf("top - up %s, %lu processes, %d threads\n", up, (unsigned long)pl.count, nthreads);
    if (pl.detailed && span > 0)
        printf("CPU: %lu.%lu%% used, %d logical processors\n",
               (unsigned long)(total_cpu > 1000 ? 100 : total_cpu / 10),
               (unsigned long)(total_cpu > 1000 ? 0 : total_cpu % 10), tp.ncpu);
    else
        printf("CPU: measuring...\n");
    printf("Mem: %s MB total, %s MB free, %lu%% used\n\n",
           nb_format_u64(ms.dwTotalPhys >> 20, t, TRUE), nb_format_u64(ms.dwAvailPhys >> 20, a, TRUE),
           (unsigned long)ms.dwMemoryLoad);
    printf("%7s %-24s %6s %12s %12s %6s %12s\n", "PID", "NAME", "CPU%", "MEM KB", "PRIV KB",
           "THR", "TIME");
    for (k = 0; k < n; k++) {
        char cpu[16], mem[32], priv[32], tim[32];
        const struct nb_proc *p = rows[k].p;

        if (lines > 0 && k >= lines - 7)
            break;
        if (rows[k].cpu >= 0)
            sprintf(cpu, "%ld.%ld", rows[k].cpu / 10, rows[k].cpu % 10);
        else
            cpu[0] = '\0';
        nb_format_u64(p->ws >> 10, mem, TRUE);
        nb_format_u64(p->priv >> 10, priv, TRUE);
        if (pl.detailed)
            nb_format_span(p->kernel + p->user, tim);
        else
            tim[0] = '\0';
        printf("%7lu %-24.24s %6s %12s %12s %6lu %12s\n", (unsigned long)p->pid, p->name, cpu,
               mem, priv, (unsigned long)p->nthreads, tim);
    }
    if (tp.batch)
        printf("\n");
    fflush(stdout);
    nb_free(rows);
    if (tp.have_prev)
        nb_proc_free(&tp.prev);
    tp.prev = pl;
    tp.have_prev = TRUE;
    tp.prev_time = now;
    return TRUE;
}

/*
 * Waits ms milliseconds and reads the keys. Returns 'q' to quit, ' '
 * to update now, or 0 at the end of the time.
 */
static int tp_wait(DWORD ms)
{
    HANDLE in = GetStdHandle(STD_INPUT_HANDLE);
    DWORD mode, start = GetTickCount();
    BOOL console = GetConsoleMode(in, &mode);

    while (GetTickCount() - start < ms && !tp_stop) {
        if (console && WaitForSingleObject(in, 100) == WAIT_OBJECT_0) {
            INPUT_RECORD rec;
            DWORD got = 0;
            if (ReadConsoleInputA(in, &rec, 1, &got) && got == 1 && rec.EventType == KEY_EVENT &&
                rec.Event.KeyEvent.bKeyDown) {
                char ch = rec.Event.KeyEvent.uChar.AsciiChar;
                switch (ch) {
                case 'q': case 'Q': return 'q';
                case 'c': tp.sort = TP_CPU; return ' ';
                case 'm': tp.sort = TP_MEM; return ' ';
                case 'p': tp.sort = TP_PID; return ' ';
                case 'n': tp.sort = TP_NAME; return ' ';
                case 't': tp.sort = TP_TIME; return ' ';
                case ' ': return ' ';
                default: break;
                }
            }
        } else if (!console) {
            Sleep(100);
        }
    }
    return tp_stop ? 'q' : 0;
}

/*
 * Entry function of the "top" applet.
 */
int nb_applet_top(int argc, char **argv)
{
    struct nb_getopt go;
    unsigned long delay = 2, count = 0, n, i;
    BOOL bad = FALSE;
    SYSTEM_INFO si;
    int c;

    memset(&go, 0, sizeof go);
    memset(&tp, 0, sizeof tp);
    while ((c = nb_getopt(argc, argv, "d:n:o:p:b", &go)) != -1) {
        if (c == 'd' && nb_parse_ulong(go.arg, &n) && n >= 1 && n <= 3600)
            delay = n;
        else if (c == 'n' && nb_parse_ulong(go.arg, &n))
            count = n;
        else if (c == 'o') {
            if (lstrcmpiA(go.arg, "cpu") == 0)
                tp.sort = TP_CPU;
            else if (lstrcmpiA(go.arg, "mem") == 0)
                tp.sort = TP_MEM;
            else if (lstrcmpiA(go.arg, "pid") == 0)
                tp.sort = TP_PID;
            else if (lstrcmpiA(go.arg, "name") == 0)
                tp.sort = TP_NAME;
            else if (lstrcmpiA(go.arg, "time") == 0)
                tp.sort = TP_TIME;
            else
                bad = TRUE;
        } else if (c == 'p') {
            char list[256];
            char *tok;
            lstrcpynA(list, go.arg, sizeof list);
            for (tok = strtok(list, ","); tok != NULL && tp.npids < TP_MAX_PIDS;
                 tok = strtok(NULL, ",")) {
                if (!nb_parse_ulong(tok, &n)) {
                    bad = TRUE;
                    break;
                }
                tp.pids[tp.npids++] = (DWORD)n;
            }
        } else if (c == 'b')
            tp.batch = TRUE;
        else
            bad = TRUE;
    }
    if (bad || go.index < argc) {
        fprintf(stderr, "Usage: top [-d seconds] [-n count] [-o cpu|mem|pid|name|time] "
                        "[-p pid,...] [-b]\n");
        return 2;
    }
    GetSystemInfo(&si);
    tp.ncpu = si.dwNumberOfProcessors > 0 ? (int)si.dwNumberOfProcessors : 1;
    tp_stop = 0;
    SetConsoleCtrlHandler(tp_ctrl, TRUE);

    /* A first snapshot, without output, gives the CPU column a base. */
    if (nb_proc_snapshot(&tp.prev, FALSE) != 0) {
        fprintf(stderr, "top: cannot read the process list\n");
        return 1;
    }
    tp.have_prev = TRUE;
    tp.prev_time = nb_now();
    Sleep(500);
    for (i = 0; !tp_stop && (count == 0 || i < count); i++) {
        if (i > 0 && tp_wait(delay * 1000) == 'q')
            break;
        if (!tp_view())
            break;
    }
    SetConsoleCtrlHandler(tp_ctrl, FALSE);
    if (tp.have_prev)
        nb_proc_free(&tp.prev);
    return 0;
}
