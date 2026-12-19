/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * cpustres.cpp - The "cpustres" applet. Puts a load on the processors
 * with busy threads.
 *
 * The functions are the same as those of CPU Stress.
 *
 * Usage: cpustres [-t threads] [-l percent] [-d seconds] [-p priority]
 *   -t  The number of busy threads. The default is the number of
 *       logical processors.
 *   -l  The load of each thread, 1 to 100 percent. The default is 100.
 *       Low is 25, medium is 50 and busy is 75.
 *   -d  Stop after this number of seconds. The default is until CTRL+C.
 *   -p  The thread priority: idle, low, normal (the default), high or
 *       max.
 *
 * Each thread is busy for "percent" of each 100 ms period, and sleeps
 * for the remainder.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbutil.h"

#define CS_MAX_THREADS 256
#define CS_PERIOD_MS 100

/* The settings and the stop flag, which all threads read. */
static struct {
    DWORD busy_ms;
    volatile LONG stop;
    volatile LONG loops;
} cs;

/*
 * Thread function: is busy for cs.busy_ms of each period, then sleeps.
 */
static DWORD WINAPI cs_thread(LPVOID param)
{
    volatile DWORD sink = 0;

    (void)param;
    while (cs.stop == 0) {
        DWORD start = GetTickCount();
        while (GetTickCount() - start < cs.busy_ms && cs.stop == 0)
            sink = sink * 1103515245U + 12345U;
        if (cs.busy_ms < CS_PERIOD_MS)
            Sleep(CS_PERIOD_MS - cs.busy_ms);
        InterlockedIncrement(&cs.loops);
    }
    return sink & 0;
}

/*
 * Console control function: stops the threads on CTRL+C.
 */
static BOOL WINAPI cs_ctrl(DWORD type)
{
    (void)type;
    InterlockedExchange(&cs.stop, 1);
    return TRUE;
}

/*
 * Converts a priority name to a thread priority. Returns FALSE if the
 * name is not known.
 */
static BOOL cs_priority(const char *name, int *prio)
{
    static const struct {
        const char *name;
        int prio;
    } names[] = {{"idle", THREAD_PRIORITY_IDLE},
                 {"low", THREAD_PRIORITY_BELOW_NORMAL},
                 {"normal", THREAD_PRIORITY_NORMAL},
                 {"high", THREAD_PRIORITY_ABOVE_NORMAL},
                 {"max", THREAD_PRIORITY_HIGHEST}};
    size_t i;

    for (i = 0; i < sizeof names / sizeof names[0]; i++) {
        if (lstrcmpiA(names[i].name, name) == 0) {
            *prio = names[i].prio;
            return TRUE;
        }
    }
    return FALSE;
}

/*
 * Entry function of the "cpustres" applet.
 */
int nb_applet_cpustres(int argc, char **argv)
{
    HANDLE threads[CS_MAX_THREADS];
    SYSTEM_INFO si;
    struct nb_getopt go;
    unsigned long count, percent = 100, seconds = 0;
    int prio = THREAD_PRIORITY_NORMAL, c;
    DWORD i, made = 0, start;

    GetSystemInfo(&si);
    count = si.dwNumberOfProcessors;
    memset(&cs, 0, sizeof cs);
    memset(&go, 0, sizeof go);
    while ((c = nb_getopt(argc, argv, "t:l:d:p:", &go)) != -1) {
        BOOL ok = FALSE;
        if (c == 't')
            ok = nb_parse_ulong(go.arg, &count) && count >= 1 && count <= CS_MAX_THREADS;
        else if (c == 'l')
            ok = nb_parse_ulong(go.arg, &percent) && percent >= 1 && percent <= 100;
        else if (c == 'd')
            ok = nb_parse_ulong(go.arg, &seconds);
        else if (c == 'p')
            ok = cs_priority(go.arg, &prio);
        if (!ok) {
            fprintf(stderr, "Usage: cpustres [-t threads] [-l percent] [-d seconds] "
                            "[-p idle|low|normal|high|max]\n");
            return 2;
        }
    }
    if (go.index < argc) {
        fprintf(stderr, "Usage: cpustres [-t threads] [-l percent] [-d seconds] [-p priority]\n");
        return 2;
    }
    cs.busy_ms = (DWORD)(CS_PERIOD_MS * percent / 100);
    SetConsoleCtrlHandler(cs_ctrl, TRUE);
    for (i = 0; i < count; i++) {
        threads[made] = CreateThread(NULL, 0, cs_thread, NULL, 0, NULL);
        if (threads[made] == NULL)
            break;
        SetThreadPriority(threads[made], prio);
        made++;
    }
    printf("cpustres: %lu threads at %lu%% load", (unsigned long)made, percent);
    if (seconds != 0)
        printf(" for %lu seconds", seconds);
    printf(". Push CTRL+C to stop.\n");
    fflush(stdout);
    start = GetTickCount();
    while (cs.stop == 0 && (seconds == 0 || GetTickCount() - start < seconds * 1000UL))
        Sleep(100);
    InterlockedExchange(&cs.stop, 1);
    for (i = 0; i < made; i++) {
        WaitForSingleObject(threads[i], INFINITE);
        CloseHandle(threads[i]);
    }
    SetConsoleCtrlHandler(cs_ctrl, FALSE);
    printf("cpustres: stopped after %lu.%lu seconds (%ld periods)\n",
           (unsigned long)((GetTickCount() - start) / 1000),
           (unsigned long)((GetTickCount() - start) % 1000 / 100), (long)cs.loops);
    return made == count ? 0 : 1;
}
