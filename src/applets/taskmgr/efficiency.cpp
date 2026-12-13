/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * efficiency.cpp - The efficiency mode of the taskmgr applet.
 *
 * Windows 11 Task Manager gives a process in efficiency mode a low base
 * priority and turns on its execution speed throttling (EcoQoS). This
 * file does the same. SetProcessInformation with ProcessPowerThrottling
 * needs Windows 10 1709 or later. On older versions, efficiency mode
 * only sets the priority.
 */
#include <string.h>

#include "../../lib/nbutil.h"
#include "efficiency.h"

#define TM_ECO_MAX 256
#define TM_PROCESS_POWER_THROTTLING 4  /* ProcessPowerThrottling */
#define TM_THROTTLE_EXECUTION_SPEED 0x1

/* PROCESS_POWER_THROTTLING_STATE. */
struct tm_throttle {
    ULONG version, control_mask, state_mask;
};

/* A process that the task manager put in efficiency mode. */
struct tm_eco_proc {
    DWORD pid;
    ULONGLONG create;
};

typedef BOOL(WINAPI *tm_procinfo_fn)(HANDLE, int, LPVOID, DWORD);

static struct tm_eco_proc tm_eco[TM_ECO_MAX];
static int tm_neco;

/*
 * Returns the index of a process in the list of the task manager, or
 * -1 if it is not there.
 */
static int tm_eco_find(DWORD pid, ULONGLONG create)
{
    int i;
    for (i = 0; i < tm_neco; i++)
        if (tm_eco[i].pid == pid && tm_eco[i].create == create)
            return i;
    return -1;
}

/*
 * Turns the efficiency mode of a process on or off. Returns FALSE on
 * error; then GetLastError() has the reason.
 */
BOOL tm_eco_set(DWORD pid, ULONGLONG create, BOOL on)
{
    tm_procinfo_fn set = (tm_procinfo_fn)(void *)nb_proc("kernel32.dll", "SetProcessInformation");
    struct tm_throttle st;
    HANDLE h;
    BOOL ok;
    int i;

    h = OpenProcess(PROCESS_SET_INFORMATION | 0x1000 /* QUERY_LIMITED */, FALSE, pid);
    if (h == NULL)
        h = OpenProcess(PROCESS_SET_INFORMATION, FALSE, pid);
    if (h == NULL)
        return FALSE;
    ok = SetPriorityClass(h, on ? IDLE_PRIORITY_CLASS : NORMAL_PRIORITY_CLASS);
    if (ok && set != NULL) {
        memset(&st, 0, sizeof st);
        st.version = 1;
        /* On: control and turn on the throttling. Off: give the
         * decision back to Windows (no control bits). */
        st.control_mask = on ? TM_THROTTLE_EXECUTION_SPEED : 0;
        st.state_mask = on ? TM_THROTTLE_EXECUTION_SPEED : 0;
        set(h, TM_PROCESS_POWER_THROTTLING, &st, sizeof st); /* The priority is enough. */
    }
    CloseHandle(h);
    if (!ok)
        return FALSE;
    i = tm_eco_find(pid, create);
    if (on && i < 0 && tm_neco < TM_ECO_MAX) {
        tm_eco[tm_neco].pid = pid;
        tm_eco[tm_neco].create = create;
        tm_neco++;
    } else if (!on && i >= 0) {
        tm_eco[i] = tm_eco[--tm_neco];
    }
    return TRUE;
}

/*
 * Returns TRUE if this task manager put a process in efficiency mode.
 * The applet does not ask Windows about processes that other programs
 * throttle, because that needs a handle to each process each second.
 */
BOOL tm_eco_get(DWORD pid, ULONGLONG create)
{
    return tm_eco_find(pid, create) >= 0;
}
