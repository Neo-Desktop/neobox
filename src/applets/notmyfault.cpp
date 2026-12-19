/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * notmyfault.cpp - The "notmyfault" applet. Stops the system on
 * purpose, hangs a processor or leaks kernel pool, to test crash dumps,
 * debuggers and monitoring.
 *
 * The functions are the same as those of NotMyFault.
 *
 * Usage: notmyfault -c | -i | -s | -h [-y]
 *        notmyfault -l paged|nonpaged MB [-y]
 *        notmyfault -f
 *   -c  Stop the system now (bug check 0xE2, MANUALLY_INITIATED_CRASH).
 *   -i  Use an invalid address at DISPATCH_LEVEL (bug check 0xD1).
 *   -s  Use all of the kernel stack (bug check 0x7F).
 *   -h  Hang one processor at DISPATCH_LEVEL. Only a restart stops it.
 *   -l  Leak MB megabytes of paged or nonpaged pool. The driver stays
 *       loaded and keeps the pool until "notmyfault -f".
 *   -f  Free the leaked pool and unload the driver.
 *   -y  Do not ask for "yes" first.
 *
 * The applet uses the neobox driver (refer to "kdriver"). Unsaved data
 * in all programs is lost when the system stops.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbkdrv.h"
#include "../lib/nbutil.h"

/*
 * Asks the user to type "yes". Returns TRUE if the user did.
 */
static BOOL nf_confirm(const char *what)
{
    char line[16];

    fprintf(stderr, "notmyfault: this will %s. Unsaved data in all programs is lost.\n"
                    "Type yes to continue: ",
            what);
    fflush(stderr);
    if (fgets(line, sizeof line, stdin) == NULL)
        return FALSE;
    line[strcspn(line, "\r\n")] = '\0';
    return lstrcmpiA(line, "yes") == 0;
}

/*
 * Writes the usage text to standard error.
 */
static void nf_usage(void)
{
    fprintf(stderr, "Usage: notmyfault -c | -i | -s | -h [-y]\n"
                    "       notmyfault -l paged|nonpaged MB [-y]\n"
                    "       notmyfault -f\n"
                    "  -c  Bug check 0xE2.   -i  Bug check 0xD1.   -s  Bug check 0x7F.\n"
                    "  -h  Hang a processor. -l  Leak pool.        -f  Free the pool.\n"
                    "  -y  Do not ask first.\n");
}

/*
 * Entry function of the "notmyfault" applet.
 */
int nb_applet_notmyfault(int argc, char **argv)
{
    struct nb_getopt go;
    struct nb_kdrv k;
    unsigned long kind = 0, mb = 0;
    const char *pool = NULL;
    BOOL yes = FALSE, free_pool = FALSE;
    int c, modes = 0;
    DWORD err;

    memset(&go, 0, sizeof go);
    for (;;) {
        c = nb_getopt(argc, argv, "cishl:fy", &go);
        if (c == -1) {
            /* The MB operand of -l can come before other options. */
            if (pool != NULL && mb == 0 && go.index < argc &&
                nb_parse_ulong(argv[go.index], &mb) && mb >= 1 && mb <= 65536) {
                go.index++;
                continue;
            }
            break;
        }
        switch (c) {
        case 'c': kind = NBK_FAULT_BUGCHECK; modes++; break;
        case 'i': kind = NBK_FAULT_IRQL; modes++; break;
        case 's': kind = NBK_FAULT_STACK; modes++; break;
        case 'h': kind = NBK_FAULT_HANG; modes++; break;
        case 'l': pool = go.arg; modes++; break;
        case 'f': free_pool = TRUE; modes++; break;
        case 'y': yes = TRUE; break;
        default: nf_usage(); return 2;
        }
    }
    if (pool != NULL &&
        ((lstrcmpiA(pool, "paged") != 0 && lstrcmpiA(pool, "nonpaged") != 0) || mb == 0)) {
        nf_usage();
        return 2;
    }
    if (modes != 1 || go.index < argc) {
        nf_usage();
        return 2;
    }
    if (kind != 0 && !yes &&
        !nf_confirm(kind == NBK_FAULT_HANG ? "hang a processor until you restart the computer"
                                           : "stop the system with a blue screen")) {
        fprintf(stderr, "notmyfault: stopped; nothing changed\n");
        return 1;
    }
    if (pool != NULL && !yes && !nf_confirm("leak kernel pool until \"notmyfault -f\"")) {
        fprintf(stderr, "notmyfault: stopped; nothing changed\n");
        return 1;
    }
    memset(&k, 0, sizeof k);
    err = nb_kdrv_open(&k);
    if (err != NO_ERROR) {
        nb_kdrv_error("notmyfault", err);
        return 1;
    }
    if (kind != 0) {
        struct nbk_fault f;
        f.kind = kind;
        f.confirm = NBK_CONFIRM;
        fflush(stdout);
        err = nb_kdrv_ioctl(&k, IOCTL_NBK_FAULT, &f, sizeof f, NULL, 0, NULL);
        /* Only an unknown kind returns. */
        nb_win_error("notmyfault", "the driver did not make the fault", err);
        nb_kdrv_close(&k);
        return 1;
    }
    {
        struct nbk_leak l;
        memset(&l, 0, sizeof l);
        l.paged = pool != NULL && lstrcmpiA(pool, "paged") == 0;
        l.megabytes = free_pool ? 0 : mb;
        err = nb_kdrv_ioctl(&k, IOCTL_NBK_LEAK, &l, sizeof l, &l, sizeof l, NULL);
        if (err != NO_ERROR && !free_pool)
            fprintf(stderr, "notmyfault: the pool is full before %lu MB\n", mb);
        printf("Leaked pool now: %lu MB paged, %lu MB nonpaged.\n", l.total_paged_mb,
               l.total_nonpaged_mb);
        /* Keep the driver, so that the pool stays leaked. */
        k.keep = !free_pool;
        k.started = TRUE;
    }
    nb_kdrv_close(&k);
    return 0;
}
