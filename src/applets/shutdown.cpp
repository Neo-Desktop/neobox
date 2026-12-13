/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * shutdown.cpp - The "shutdown" applet. Shuts down, restarts, logs off,
 * locks, suspends or hibernates a computer.
 *
 * The functions are the same as those of PsShutdown.
 *
 * Usage: shutdown -s | -r | -k | -o | -h | -d | -l | -a
 *                 [-f] [-t seconds] [-m "message"] [\\computer]
 *   -s  Shut down without power off.
 *   -r  Restart.
 *   -k  Shut down and power off.
 *   -o  Log off the user.
 *   -h  Hibernate.
 *   -d  Suspend.
 *   -l  Lock the computer (Windows 2000 and later).
 *   -a  Stop a shutdown that has a countdown (NT only).
 *   -f  Stop applications without asking them.
 *   -t  Countdown in seconds before -s, -r or -k. The default is 20.
 *   -m  Message to show to the user during the countdown (NT only).
 *
 * A remote computer (NT only) accepts -s, -r and -a.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbutil.h"

#ifndef EWX_FORCEIFHUNG
#define EWX_FORCEIFHUNG 0x00000010
#endif

typedef BOOL(WINAPI *initiate_fn)(LPSTR, LPSTR, DWORD, BOOL, BOOL);
typedef BOOL(WINAPI *abort_fn)(LPSTR);
typedef BOOL(WINAPI *lock_fn)(void);
typedef BOOLEAN(WINAPI *suspend_state_fn)(BOOLEAN, BOOLEAN, BOOLEAN);
typedef BOOL(WINAPI *system_power_fn)(BOOL, BOOL);

/*
 * Writes the usage text to standard error.
 */
static void sd_usage(void)
{
    fprintf(stderr,
            "Usage: shutdown -s|-r|-k|-o|-h|-d|-l|-a [-f] [-t seconds] [-m \"message\"]\n"
            "                [\\\\computer]\n"
            "  -s  Shut down.            -r  Restart.\n"
            "  -k  Power off.            -o  Log off.\n"
            "  -h  Hibernate.            -d  Suspend.\n"
            "  -l  Lock.                 -a  Abort a countdown.\n"
            "  -f  Force applications to close.\n"
            "  -t  Countdown in seconds (default 20).\n"
            "  -m  Message to show during the countdown.\n");
}

/*
 * Waits for the countdown and writes the remaining seconds. The applet
 * uses it when Windows does not have InitiateSystemShutdown.
 */
static void sd_countdown(unsigned long secs)
{
    while (secs > 0) {
        printf("\rShutdown in %lu seconds... ", secs);
        fflush(stdout);
        Sleep(1000);
        secs--;
    }
    printf("\n");
}

/*
 * Hibernates (hibernate TRUE) or suspends the computer. Returns TRUE if
 * Windows accepted the request.
 */
static BOOL sd_sleep(BOOL hibernate, BOOL force)
{
    suspend_state_fn set_state =
        (suspend_state_fn)(void *)nb_proc("powrprof.dll", "SetSuspendState");
    system_power_fn set_power =
        (system_power_fn)(void *)nb_proc("kernel32.dll", "SetSystemPowerState");

    nb_enable_privilege("SeShutdownPrivilege");
    if (set_state != NULL)
        return set_state((BOOLEAN)hibernate, (BOOLEAN)force, FALSE) != 0;
    if (set_power != NULL)
        return set_power(!hibernate, force);
    SetLastError(ERROR_CALL_NOT_IMPLEMENTED);
    return FALSE;
}

/*
 * Entry function of the "shutdown" applet.
 */
int nb_applet_shutdown(int argc, char **argv)
{
    struct nb_getopt g;
    char action = 0;
    BOOL force = FALSE;
    unsigned long secs = 20;
    char *message = NULL;
    char *machine = NULL;
    BOOL ok;
    int c;

    memset(&g, 0, sizeof g);
    while ((c = nb_getopt(argc, argv, "srkohdlaft:m:cv:n:?", &g)) != -1) {
        switch (c) {
        case 's': case 'r': case 'k': case 'o': case 'h': case 'd': case 'l': case 'a':
            if (action != 0 && action != c) {
                fprintf(stderr, "shutdown: give only one action\n");
                return 1;
            }
            action = (char)c;
            break;
        case 'f': force = TRUE; break;
        case 't':
            if (!nb_parse_ulong(g.arg, &secs)) {
                sd_usage();
                return 1;
            }
            break;
        case 'm': message = (char *)g.arg; break;
        case 'c': case 'v': case 'n': break; /* Accepted for compatibility. */
        default: sd_usage(); return 1;
        }
    }
    if (g.index < argc) {
        if (argv[g.index][0] != '\\' || argv[g.index][1] != '\\') {
            sd_usage();
            return 1;
        }
        machine = argv[g.index];
        if (action != 's' && action != 'r' && action != 'a') {
            fprintf(stderr, "shutdown: a remote computer accepts only -s, -r and -a\n");
            return 1;
        }
    }
    if (action == 0) {
        sd_usage();
        return 1;
    }

    switch (action) {
    case 'a': {
        abort_fn abort_sd = (abort_fn)(void *)nb_proc("advapi32.dll", "AbortSystemShutdownA");
        nb_enable_privilege(machine ? "SeRemoteShutdownPrivilege" : "SeShutdownPrivilege");
        if (abort_sd == NULL) {
            fprintf(stderr, "shutdown: -a needs Windows NT\n");
            return 1;
        }
        ok = abort_sd(machine);
        if (ok)
            printf("Shutdown aborted.\n");
        break;
    }
    case 'l': {
        lock_fn lock = (lock_fn)(void *)nb_proc("user32.dll", "LockWorkStation");
        if (lock == NULL) {
            fprintf(stderr, "shutdown: -l needs Windows 2000 or later\n");
            return 1;
        }
        ok = lock();
        break;
    }
    case 'h':
    case 'd':
        ok = sd_sleep(action == 'h', force);
        break;
    case 'o':
        ok = ExitWindowsEx(EWX_LOGOFF | (force ? EWX_FORCE : 0), 0);
        break;
    default: { /* 's', 'r', 'k' */
        initiate_fn initiate =
            (initiate_fn)(void *)nb_proc("advapi32.dll", "InitiateSystemShutdownA");
        UINT flags;

        nb_enable_privilege(machine ? "SeRemoteShutdownPrivilege" : "SeShutdownPrivilege");
        if (initiate != NULL && action != 'k' && (secs > 0 || message != NULL || machine)) {
            ok = initiate(machine, message, secs, force, action == 'r');
            if (ok)
                printf("%s %s in %lu seconds.\n", machine ? machine : "This computer",
                       action == 'r' ? "will restart" : "will shut down", secs);
            break;
        }
        if (machine != NULL) {
            fprintf(stderr, "shutdown: remote shutdown needs Windows NT\n");
            return 1;
        }
        if (message != NULL)
            printf("%s\n", message);
        sd_countdown(secs);
        flags = action == 'r' ? EWX_REBOOT : action == 'k' ? EWX_POWEROFF : EWX_SHUTDOWN;
        ok = ExitWindowsEx(flags | (force ? EWX_FORCE : 0), 0);
        break;
    }
    }
    if (!ok) {
        nb_win_error("shutdown", "the request failed", GetLastError());
        return 1;
    }
    return 0;
}
