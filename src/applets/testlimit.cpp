/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * testlimit.cpp - The "testlimit" applet. Makes objects until Windows
 * refuses a new one, to find a limit of the system.
 *
 * The functions are the same as those of Testlimit.
 *
 * Usage: testlimit -m|-d|-r [MB] [-c count] [-w]
 *        testlimit -t|-h|-g|-u|-p [-c count] [-w]
 *   -m  Commit memory in blocks of MB megabytes (default 1).
 *   -d  The same as -m, and also write to each page (uses RAM).
 *   -r  Reserve address space in blocks of MB megabytes (default 1).
 *   -t  Make threads that wait.
 *   -h  Make handles (copies of one event handle).
 *   -g  Make GDI objects (brushes).
 *   -u  Make USER objects (menus).
 *   -p  Start copies of neobox that wait. Needs -c.
 *   -c  Stop after this number of objects. The default is until the
 *       limit.
 *   -w  Wait for ENTER before the applet releases the objects.
 *
 * The applet writes the count every second and the result at the end.
 * Without -c, -m and -d can use all of the commit limit, which makes
 * other programs fail until the applet stops.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbutil.h"

/* The kinds of objects. */
enum tl_kind { TL_COMMIT, TL_TOUCH, TL_RESERVE, TL_THREAD, TL_HANDLE, TL_GDI, TL_USER, TL_PROC };

/* The names of the kinds, for the result line. */
static const char *const tl_names[] = {"MB committed",  "MB committed and used",
                                       "MB reserved",   "threads",
                                       "handles",       "GDI objects",
                                       "USER objects",  "processes"};

/* The objects that the applet made, so that it can release them. */
static struct {
    void **items;
    size_t count, cap;
    HANDLE stop_event;
} tl;

/*
 * Keeps an object. Returns FALSE if there is not sufficient memory.
 */
static BOOL tl_keep(void *item)
{
    if (tl.count == tl.cap) {
        size_t cap = tl.cap ? tl.cap * 2 : 1024;
        void **more = (void **)realloc(tl.items, cap * sizeof *more);
        if (more == NULL)
            return FALSE;
        tl.items = more;
        tl.cap = cap;
    }
    tl.items[tl.count++] = item;
    return TRUE;
}

/*
 * Thread function of -t: waits until the applet stops.
 */
static DWORD WINAPI tl_wait_thread(LPVOID param)
{
    (void)param;
    WaitForSingleObject(tl.stop_event, INFINITE);
    return 0;
}

/*
 * Makes one object of the kind. Returns the object, or NULL at the
 * limit. *err gets the error.
 */
static void *tl_make(enum tl_kind kind, SIZE_T block, DWORD *err)
{
    void *p = NULL;

    switch (kind) {
    case TL_COMMIT:
    case TL_TOUCH:
        p = VirtualAlloc(NULL, block, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
        if (p != NULL && kind == TL_TOUCH) {
            SIZE_T off;
            for (off = 0; off < block; off += 4096)
                ((volatile BYTE *)p)[off] = 1;
        }
        break;
    case TL_RESERVE:
        p = VirtualAlloc(NULL, block, MEM_RESERVE, PAGE_NOACCESS);
        break;
    case TL_THREAD:
        /* STACK_SIZE_PARAM_IS_A_RESERVATION exists on XP and later. */
        p = CreateThread(NULL, 64 * 1024, tl_wait_thread, NULL,
                         nb_nt_at_least(5, 1) ? 0x10000 : 0, NULL);
        break;
    case TL_HANDLE: {
        HANDLE h = NULL;
        if (DuplicateHandle(GetCurrentProcess(), tl.stop_event, GetCurrentProcess(), &h, 0,
                            FALSE, DUPLICATE_SAME_ACCESS))
            p = h;
        break;
    }
    case TL_GDI:
        p = CreateSolidBrush(RGB(tl.count & 0xFF, 0, 0));
        break;
    case TL_USER:
        p = CreateMenu();
        break;
    case TL_PROC: {
        char self[MAX_PATH], cmd[MAX_PATH + 64];
        STARTUPINFOA si;
        PROCESS_INFORMATION pi;
        GetModuleFileNameA(NULL, self, sizeof self);
        _snprintf(cmd, sizeof cmd, "\"%s\" testlimit --wait-child", self);
        cmd[sizeof cmd - 1] = '\0';
        memset(&si, 0, sizeof si);
        si.cb = sizeof si;
        if (CreateProcessA(NULL, cmd, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi)) {
            CloseHandle(pi.hThread);
            p = pi.hProcess;
        }
        break;
    }
    }
    *err = p == NULL ? GetLastError() : 0;
    return p;
}

/*
 * Releases all objects of the kind.
 */
static void tl_release(enum tl_kind kind)
{
    size_t i;

    SetEvent(tl.stop_event);
    for (i = 0; i < tl.count; i++) {
        void *p = tl.items[i];
        switch (kind) {
        case TL_COMMIT:
        case TL_TOUCH:
        case TL_RESERVE: VirtualFree(p, 0, MEM_RELEASE); break;
        case TL_THREAD:
            WaitForSingleObject((HANDLE)p, 5000);
            CloseHandle((HANDLE)p);
            break;
        case TL_HANDLE: CloseHandle((HANDLE)p); break;
        case TL_GDI: DeleteObject((HGDIOBJ)p); break;
        case TL_USER: DestroyMenu((HMENU)p); break;
        case TL_PROC:
            TerminateProcess((HANDLE)p, 0);
            CloseHandle((HANDLE)p);
            break;
        }
    }
    free(tl.items);
    tl.items = NULL;
    tl.count = tl.cap = 0;
}

/*
 * Writes the usage text to standard error.
 */
static void tl_usage(void)
{
    fprintf(stderr, "Usage: testlimit -m|-d|-r [MB] [-c count] [-w]\n"
                    "       testlimit -t|-h|-g|-u|-p [-c count] [-w]\n"
                    "  -m  Commit memory.   -d  Commit and use memory.   -r  Reserve memory.\n"
                    "  -t  Threads.  -h  Handles.  -g  GDI objects.  -u  USER objects.\n"
                    "  -p  Processes (needs -c).\n"
                    "  -c  Stop after this number of objects.  -w  Wait for ENTER at the end.\n");
}

/*
 * Entry function of the "testlimit" applet.
 */
int nb_applet_testlimit(int argc, char **argv)
{
    enum tl_kind kind = TL_COMMIT;
    unsigned long count = 0, mb = 1;
    struct nb_getopt go;
    BOOL wait = FALSE;
    DWORD err = 0, last;
    int c, kinds = 0;

    if (argc == 2 && strcmp(argv[1], "--wait-child") == 0) {
        Sleep(INFINITE);
        return 0;
    }
    memset(&tl, 0, sizeof tl);
    memset(&go, 0, sizeof go);
    for (;;) {
        c = nb_getopt(argc, argv, "mdrthgupc:w", &go);
        if (c == -1) {
            /* The MB operand of -m, -d and -r can come before other options. */
            if (go.index < argc && kind <= TL_RESERVE && kinds == 1 && mb == 1 &&
                nb_parse_ulong(argv[go.index], &mb) && mb >= 1 && mb <= 1024) {
                go.index++;
                continue;
            }
            break;
        }
        switch (c) {
        case 'm': kind = TL_COMMIT; kinds++; break;
        case 'd': kind = TL_TOUCH; kinds++; break;
        case 'r': kind = TL_RESERVE; kinds++; break;
        case 't': kind = TL_THREAD; kinds++; break;
        case 'h': kind = TL_HANDLE; kinds++; break;
        case 'g': kind = TL_GDI; kinds++; break;
        case 'u': kind = TL_USER; kinds++; break;
        case 'p': kind = TL_PROC; kinds++; break;
        case 'w': wait = TRUE; break;
        case 'c':
            if (!nb_parse_ulong(go.arg, &count) || count == 0) {
                tl_usage();
                return 2;
            }
            break;
        default:
            tl_usage();
            return 2;
        }
    }
    if (kinds != 1 || go.index < argc || (kind == TL_PROC && count == 0)) {
        tl_usage();
        return 2;
    }
    tl.stop_event = CreateEventA(NULL, TRUE, FALSE, NULL);
    if (tl.stop_event == NULL) {
        nb_win_error("testlimit", "cannot make an event", GetLastError());
        return 1;
    }
    last = GetTickCount();
    while (count == 0 || tl.count < count) {
        void *p = tl_make(kind, (SIZE_T)mb << 20, &err);
        if (p == NULL || !tl_keep(p)) {
            if (p != NULL)
                err = ERROR_NOT_ENOUGH_MEMORY;
            break;
        }
        if (GetTickCount() - last >= 1000) {
            last = GetTickCount();
            fprintf(stderr, "testlimit: %lu so far\n",
                    (unsigned long)(kind <= TL_RESERVE ? tl.count * mb : tl.count));
        }
    }
    printf("testlimit: %lu %s", (unsigned long)(kind <= TL_RESERVE ? tl.count * mb : tl.count),
           tl_names[kind]);
    if (count != 0 && tl.count >= count)
        printf(" (the count of -c)\n");
    else {
        char text[256];
        if (FormatMessageA(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, NULL, err,
                           0, text, sizeof text, NULL) == 0)
            sprintf(text, "error %lu", (unsigned long)err);
        text[strcspn(text, "\r\n")] = '\0';
        printf(" (the limit: %s)\n", text);
    }
    fflush(stdout);
    if (wait) {
        printf("Push ENTER to release the objects.\n");
        fflush(stdout);
        getchar();
    }
    tl_release(kind);
    CloseHandle(tl.stop_event);
    return 0;
}
