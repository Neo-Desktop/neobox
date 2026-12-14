/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * desktops.cpp - The "desktops" applet. Shows the window stations and
 * their desktops, makes a new desktop with a program on it, or switches
 * to a desktop.
 *
 * The functions are the same as those of Desktops (without the hot
 * keys and the tray icon).
 *
 * Usage: desktops [-c]
 *        desktops -n name [-k] [command]
 *        desktops -s name
 *   (none)  Show each desktop of each window station. "current" marks
 *           the desktop of this program, and "input" marks the desktop
 *           that gets the keyboard and the mouse.
 *   -c      Write CSV.
 *   -n      Make the desktop "name" (or open it if it exists), start the
 *           command on it, and switch to it. The default command is
 *           cmd.exe.
 *   -k      With -n: do not switch to the new desktop.
 *   -s      Switch to the desktop "name", for example Default.
 *
 * Desktops are on the NT family only. To go back from a new desktop,
 * type "neobox desktops -s Default" in the command prompt on it.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbutil.h"

/*
 * The desktop functions of user32.dll. The applet loads them at run
 * time, because Windows 9x does not have all of them.
 */
static struct {
    BOOL(WINAPI *GetUserObjectInformationA)(HANDLE, int, PVOID, DWORD, LPDWORD);
    BOOL(WINAPI *EnumDesktopsA)(HWINSTA, DESKTOPENUMPROCA, LPARAM);
    HWINSTA(WINAPI *GetProcessWindowStation)(void);
    HWINSTA(WINAPI *OpenWindowStationA)(LPCSTR, BOOL, ACCESS_MASK);
    BOOL(WINAPI *CloseWindowStation)(HWINSTA);
    HDESK(WINAPI *GetThreadDesktop)(DWORD);
    HDESK(WINAPI *OpenInputDesktop)(DWORD, BOOL, ACCESS_MASK);
    BOOL(WINAPI *CloseDesktop)(HDESK);
    BOOL(WINAPI *EnumWindowStationsA)(WINSTAENUMPROCA, LPARAM);
    BOOL(WINAPI *SwitchDesktop)(HDESK);
    HDESK(WINAPI *CreateDesktopA)(LPCSTR, LPCSTR, LPDEVMODEA, DWORD, ACCESS_MASK,
                                  LPSECURITY_ATTRIBUTES);
    HDESK(WINAPI *OpenDesktopA)(LPCSTR, DWORD, BOOL, ACCESS_MASK);
} dk;

/* Loads one function of user32.dll into the member of dk with its name. */
#define DK_LOAD(fn) dk.fn = (decltype(dk.fn))(void *)nb_proc("user32.dll", #fn)

/*
 * Loads the desktop functions into dk. Returns TRUE if all are present.
 */
static BOOL dk_load(void)
{
    DK_LOAD(GetUserObjectInformationA);
    DK_LOAD(EnumDesktopsA);
    DK_LOAD(GetProcessWindowStation);
    DK_LOAD(OpenWindowStationA);
    DK_LOAD(CloseWindowStation);
    DK_LOAD(GetThreadDesktop);
    DK_LOAD(OpenInputDesktop);
    DK_LOAD(CloseDesktop);
    DK_LOAD(EnumWindowStationsA);
    DK_LOAD(SwitchDesktop);
    DK_LOAD(CreateDesktopA);
    DK_LOAD(OpenDesktopA);
    return dk.GetUserObjectInformationA != NULL &&
           dk.EnumDesktopsA != NULL &&
           dk.GetProcessWindowStation != NULL &&
           dk.OpenWindowStationA != NULL &&
           dk.CloseWindowStation != NULL &&
           dk.GetThreadDesktop != NULL &&
           dk.OpenInputDesktop != NULL &&
           dk.CloseDesktop != NULL &&
           dk.EnumWindowStationsA != NULL &&
           dk.SwitchDesktop != NULL &&
           dk.CreateDesktopA != NULL &&
           dk.OpenDesktopA != NULL;
}

/* The data for the desktop enumeration of one window station. */
struct dk_state {
    const char *station;
    char current_station[128];
    char current_desktop[128];
    char input_desktop[128];
    BOOL csv;
    int count;
};

/*
 * Writes the name of the user object h into buf (size bytes). buf gets
 * an empty string if the name is not available.
 */
static void dk_object_name(HANDLE h, char *buf, DWORD size)
{
    DWORD need = 0;

    buf[0] = '\0';
    if (h == NULL || !dk.GetUserObjectInformationA(h, UOI_NAME, buf, size, &need))
        buf[0] = '\0';
}

/*
 * Callback of EnumDesktopsA. Shows one desktop. Always returns TRUE to
 * continue the enumeration.
 */
static BOOL CALLBACK dk_desktop_cb(LPSTR name, LPARAM lp)
{
    struct dk_state *st = (struct dk_state *)lp;
    BOOL here = lstrcmpiA(st->station, st->current_station) == 0;
    char marks[32];

    marks[0] = '\0';
    if (here && lstrcmpiA(name, st->current_desktop) == 0)
        lstrcatA(marks, "current");
    if (lstrcmpiA(st->station, "WinSta0") == 0 && lstrcmpiA(name, st->input_desktop) == 0) {
        if (marks[0])
            lstrcatA(marks, ", ");
        lstrcatA(marks, "input");
    }
    if (st->csv) {
        nb_csv_field(st->station, FALSE);
        nb_csv_field(name, FALSE);
        nb_csv_field(marks, TRUE);
    } else {
        printf("%-20s %-24s %s\n", st->station, name, marks);
    }
    st->count++;
    return TRUE;
}

/*
 * Callback of EnumWindowStationsA. Lists the desktops of one window
 * station. Always returns TRUE to continue the enumeration.
 */
static BOOL CALLBACK dk_station_cb(LPSTR name, LPARAM lp)
{
    struct dk_state *st = (struct dk_state *)lp;
    HWINSTA ws;
    int before = st->count;

    st->station = name;
    if (lstrcmpiA(name, st->current_station) == 0) {
        dk.EnumDesktopsA(dk.GetProcessWindowStation(), dk_desktop_cb, lp);
    } else {
        ws = dk.OpenWindowStationA(name, FALSE, WINSTA_ENUMDESKTOPS);
        if (ws != NULL) {
            dk.EnumDesktopsA(ws, dk_desktop_cb, lp);
            dk.CloseWindowStation(ws);
        }
    }
    if (st->count == before) {
        /* No access to the desktops of this window station. */
        if (st->csv) {
            nb_csv_field(name, FALSE);
            nb_csv_field(NULL, FALSE);
            nb_csv_field("no access", TRUE);
        } else {
            printf("%-20s %-24s %s\n", name, "", "(no access)");
        }
    }
    return TRUE;
}

/*
 * Shows all window stations and desktops. Returns the exit code.
 */
static int dk_list(BOOL csv)
{
    struct dk_state st;
    HDESK input;

    memset(&st, 0, sizeof st);
    st.csv = csv;
    dk_object_name(dk.GetProcessWindowStation(), st.current_station, sizeof st.current_station);
    dk_object_name(dk.GetThreadDesktop(GetCurrentThreadId()), st.current_desktop,
                   sizeof st.current_desktop);
    input = dk.OpenInputDesktop(0, FALSE, 0);
    if (input != NULL) {
        dk_object_name(input, st.input_desktop, sizeof st.input_desktop);
        dk.CloseDesktop(input);
    }
    if (csv)
        printf("\"Window Station\",\"Desktop\",\"State\"\n");
    else
        printf("%-20s %-24s %s\n", "Window Station", "Desktop", "State");
    if (!dk.EnumWindowStationsA(dk_station_cb, (LPARAM)&st) && st.count == 0) {
        nb_win_error("desktops", "cannot list the window stations", GetLastError());
        return 1;
    }
    return 0;
}

/*
 * Switches the input to the desktop desk. Returns TRUE on success.
 */
static BOOL dk_switch(HDESK desk, const char *name)
{
    if (!dk.SwitchDesktop(desk)) {
        nb_win_error("desktops", "cannot switch to the desktop", GetLastError());
        return FALSE;
    }
    printf("Switched to the desktop %s.\n", name);
    return TRUE;
}

/*
 * Makes or opens the desktop name, starts command on it, and switches
 * to it if do_switch is TRUE. Returns the exit code.
 */
static int dk_new(const char *name, const char *command, BOOL do_switch)
{
    HDESK desk;
    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    char cmd[1024], desktop[256];
    int rc = 0;

    desk = dk.CreateDesktopA(name, NULL, NULL, 0, GENERIC_ALL, NULL);
    if (desk == NULL) {
        nb_win_error("desktops", "cannot make the desktop", GetLastError());
        return 1;
    }
    lstrcpynA(cmd, command, sizeof cmd);
    lstrcpynA(desktop, name, sizeof desktop);
    memset(&si, 0, sizeof si);
    si.cb = sizeof si;
    si.lpDesktop = desktop;
    if (!CreateProcessA(NULL, cmd, NULL, NULL, FALSE, CREATE_NEW_CONSOLE, NULL, NULL, &si, &pi)) {
        nb_win_error("desktops", "cannot start the command", GetLastError());
        dk.CloseDesktop(desk);
        return 1;
    }
    printf("Started \"%s\" (process %lu) on the desktop %s.\n", command, pi.dwProcessId, name);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    if (do_switch) {
        if (dk_switch(desk, name))
            printf("To go back, type: neobox desktops -s Default\n");
        else
            rc = 1;
    }
    dk.CloseDesktop(desk);
    return rc;
}

/*
 * Switches to the existing desktop name. Returns the exit code.
 */
static int dk_switch_to(const char *name)
{
    HDESK desk = dk.OpenDesktopA(name, 0, FALSE, DESKTOP_SWITCHDESKTOP);
    BOOL ok;

    if (desk == NULL) {
        nb_win_error("desktops", "cannot open the desktop", GetLastError());
        return 1;
    }
    ok = dk_switch(desk, name);
    dk.CloseDesktop(desk);
    return ok ? 0 : 1;
}

/*
 * Entry function of the "desktops" applet.
 */
int nb_applet_desktops(int argc, char **argv)
{
    struct nb_getopt go;
    const char *create = NULL, *target = NULL;
    BOOL csv = FALSE, keep = FALSE, bad = FALSE;
    char command[1024];
    int c, i;

    memset(&go, 0, sizeof go);
    while ((c = nb_getopt(argc, argv, "cn:ks:", &go)) != -1) {
        if (c == 'c')
            csv = TRUE;
        else if (c == 'n')
            create = go.arg;
        else if (c == 'k')
            keep = TRUE;
        else if (c == 's')
            target = go.arg;
        else
            bad = TRUE;
    }
    if ((create != NULL) + (target != NULL) + (csv ? 1 : 0) > 1 || (keep && create == NULL) ||
        (go.index < argc && create == NULL))
        bad = TRUE;
    if (bad) {
        fprintf(stderr, "Usage: desktops [-c]\n"
                        "       desktops -n name [-k] [command]\n"
                        "       desktops -s name\n"
                        "  -c  Write CSV.\n"
                        "  -n  Make a desktop, start the command on it and switch to it.\n"
                        "  -k  With -n: do not switch.\n"
                        "  -s  Switch to a desktop.\n");
        return 2;
    }
    if (nb_is_win9x() || !dk_load()) {
        fprintf(stderr, "desktops: this Windows has no desktops; use the NT family\n");
        return 1;
    }
    if (target != NULL)
        return dk_switch_to(target);
    if (create != NULL) {
        command[0] = '\0';
        for (i = go.index; i < argc; i++) {
            if (command[0])
                lstrcatA(command, " ");
            if (lstrlenA(command) + lstrlenA(argv[i]) + 4 >= (int)sizeof command)
                break;
            /* Put quotes around an argument with a space. */
            if (strchr(argv[i], ' ') != NULL) {
                lstrcatA(command, "\"");
                lstrcatA(command, argv[i]);
                lstrcatA(command, "\"");
            } else {
                lstrcatA(command, argv[i]);
            }
        }
        if (command[0] == '\0')
            lstrcpyA(command, "cmd.exe");
        return dk_new(create, command, !keep);
    }
    return dk_list(csv);
}
