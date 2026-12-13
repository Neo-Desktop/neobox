/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * efficiency.h - The efficiency mode of the taskmgr applet.
 */
#ifndef NEOBOX_TASKMGR_EFFICIENCY_H
#define NEOBOX_TASKMGR_EFFICIENCY_H

#include <windows.h>

/*
 * Turns the efficiency mode of a process on or off. On sets the
 * priority to Low and, on Windows 10 1709 and later, the power
 * throttling (EcoQoS) of the process. Off sets the priority to Normal
 * and gives the power throttling back to Windows. Returns FALSE on
 * error; then GetLastError() has the reason.
 */
BOOL tm_eco_set(DWORD pid, ULONGLONG create, BOOL on);

/*
 * Returns TRUE if this task manager put a process in efficiency mode.
 * The applet does not ask Windows about processes that other programs
 * throttle, because that needs a handle to each process each second.
 */
BOOL tm_eco_get(DWORD pid, ULONGLONG create);

#endif
