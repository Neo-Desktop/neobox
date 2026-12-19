/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * desktops.cpp - The "desktops" applet. Shows the window stations and
 * their desktops, makes a new desktop with a program on it, or switches
 * to a desktop.
 *
 * The functions are the same as those of Desktops (without the tray
 * icon).
 *
 * Usage: desktops [-c]
 *        desktops -n name [-k] [command]
 *        desktops -s name
 *        desktops -h [-x]
 *        desktops -q
 *   (none)  Show each desktop of each window station. "current" marks
 *           the desktop of this program, and "input" marks the desktop
 *           that gets the keyboard and the mouse.
 *   -c      Write CSV.
 *   -n      Make the desktop "name" (or open it if it exists), start the
 *           command on it, and switch to it. The default command is
 *           cmd.exe.
 *   -k      With -n: do not switch to the new desktop.
 *   -s      Switch to the desktop "name", for example Default.
 *   -h      Hot key mode: make four desktops (Default, Desktop2,
 *           Desktop3 and Desktop4), start Explorer on each new one,
 *           and switch with ALT+1 to ALT+4 until "desktops -q".
 *   -x      With -h: do not start Explorer on the new desktops.
 *   -q      Stop the hot key mode on all four desktops.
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
    BOOL(WINAPI *EnumDesktopWindows)(HDESK, WNDENUMPROC, LPARAM);
} dk;

#define DK_COUNT 4
#define DK_CLASS "nbDesktopsHotKeys"

/* The names of the desktops of the hot key mode. */
static const char *const dk_names[DK_COUNT] = {"Default", "Desktop2", "Desktop3", "Desktop4"};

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
    DK_LOAD(EnumDesktopWindows);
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
           dk.OpenDesktopA != NULL &&
           dk.EnumDesktopWindows != NULL;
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
 * Starts command on the desktop name. Returns TRUE on success.
 */
static BOOL dk_start_on(const char *name, const char *command)
{
    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    char cmd[MAX_PATH + 64], desktop[64];

    lstrcpynA(cmd, command, sizeof cmd);
    lstrcpynA(desktop, name, sizeof desktop);
    memset(&si, 0, sizeof si);
    si.cb = sizeof si;
    si.lpDesktop = desktop;
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    if (!CreateProcessA(NULL, cmd, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi))
        return FALSE;
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return TRUE;
}

/*
 * Window function of the hidden hot key window. ALT+n switches to
 * desktop n.
 */
static LRESULT CALLBACK dk_hot_proc(HWND w, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_HOTKEY && wp >= 1 && wp <= DK_COUNT) {
        HDESK d = dk.OpenDesktopA(dk_names[wp - 1], 0, FALSE, DESKTOP_SWITCHDESKTOP);
        if (d != NULL) {
            dk.SwitchDesktop(d);
            dk.CloseDesktop(d);
        }
        return 0;
    }
    if (msg == WM_DESTROY) {
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcA(w, msg, wp, lp);
}

/*
 * Makes the hidden hot key window on the desktop of this thread and
 * runs its message loop until "desktops -q". Returns the exit code.
 */
static int dk_hot_loop(void)
{
    WNDCLASSA wc;
    HWND w;
    MSG m;
    int i, ok = 0;

    memset(&wc, 0, sizeof wc);
    wc.lpfnWndProc = dk_hot_proc;
    wc.hInstance = GetModuleHandleA(NULL);
    wc.lpszClassName = DK_CLASS;
    RegisterClassA(&wc);
    w = CreateWindowA(DK_CLASS, "neobox desktops", 0, 0, 0, 0, 0, NULL, NULL, wc.hInstance, NULL);
    if (w == NULL)
        return 1;
    for (i = 1; i <= DK_COUNT; i++)
        if (RegisterHotKey(w, i, MOD_ALT, '0' + i))
            ok++;
    if (ok == 0) {
        DestroyWindow(w);
        return 1;
    }
    while (GetMessageA(&m, NULL, 0, 0) > 0) {
        TranslateMessage(&m);
        DispatchMessageA(&m);
    }
    for (i = 1; i <= DK_COUNT; i++)
        UnregisterHotKey(w, i);
    return 0;
}

/*
 * Starts the hot key mode. Makes the desktops, and starts Explorer and
 * a hot key copy of neobox on each new desktop. Then runs the hot key
 * window of this desktop. Returns the exit code.
 */
static int dk_hot_start(BOOL explorer)
{
    char self[MAX_PATH], cmd[MAX_PATH + 64], windir[MAX_PATH], shell[MAX_PATH + 16];
    int i;

    if (FindWindowA(DK_CLASS, NULL) != NULL) {
        fprintf(stderr, "desktops: the hot key mode runs already\n");
        return 1;
    }
    GetModuleFileNameA(NULL, self, sizeof self);
    GetWindowsDirectoryA(windir, sizeof windir);
    _snprintf(shell, sizeof shell, "%s\\explorer.exe", windir);
    shell[sizeof shell - 1] = '\0';
    for (i = 1; i < DK_COUNT; i++) {
        HDESK d = dk.OpenDesktopA(dk_names[i], 0, FALSE, GENERIC_ALL);
        BOOL fresh = d == NULL;
        if (d == NULL)
            d = dk.CreateDesktopA(dk_names[i], NULL, NULL, 0, GENERIC_ALL, NULL);
        if (d == NULL) {
            nb_win_error("desktops", "cannot make the desktop", GetLastError());
            return 1;
        }
        if (fresh && explorer && !dk_start_on(dk_names[i], shell))
            fprintf(stderr, "desktops: cannot start Explorer on %s\n", dk_names[i]);
        _snprintf(cmd, sizeof cmd, "\"%s\" desktops -H", self);
        cmd[sizeof cmd - 1] = '\0';
        if (!dk_start_on(dk_names[i], cmd))
            nb_win_error("desktops", "cannot start the hot keys", GetLastError());
        /* The desktop stays while a process is on it: keep no handle. */
        dk.CloseDesktop(d);
    }
    printf("Hot keys ALT+1 to ALT+%d switch between %s, %s, %s and %s.\n"
           "Type \"neobox desktops -q\" to stop.\n",
           DK_COUNT, dk_names[0], dk_names[1], dk_names[2], dk_names[3]);
    fflush(stdout);
    if (dk_hot_loop() != 0) {
        fprintf(stderr, "desktops: another program uses the hot keys ALT+1 to ALT+4\n");
        return 1;
    }
    return 0;
}

/*
 * EnumDesktopWindows function: closes each hot key window.
 */
static BOOL CALLBACK dk_close_cb(HWND w, LPARAM lp)
{
    char cls[64];

    if (GetClassNameA(w, cls, sizeof cls) > 0 && lstrcmpA(cls, DK_CLASS) == 0) {
        PostMessageA(w, WM_CLOSE, 0, 0);
        (*(int *)lp)++;
    }
    return TRUE;
}

/*
 * Stops the hot key mode on all desktops. Returns the exit code: 1 if
 * the mode does not run.
 */
static int dk_hot_stop(void)
{
    int i, closed = 0;

    for (i = 0; i < DK_COUNT; i++) {
        HDESK d = dk.OpenDesktopA(dk_names[i], 0, FALSE, DESKTOP_READOBJECTS | DESKTOP_ENUMERATE);
        if (d == NULL)
            continue;
        dk.EnumDesktopWindows(d, dk_close_cb, (LPARAM)&closed);
        dk.CloseDesktop(d);
    }
    if (closed == 0) {
        fprintf(stderr, "desktops: the hot key mode does not run\n");
        return 1;
    }
    printf("Stopped the hot keys on %d desktops.\n", closed);
    return 0;
}

/*
 * Entry function of the "desktops" applet.
 */
int nb_applet_desktops(int argc, char **argv)
{
    struct nb_getopt go;
    const char *create = NULL, *target = NULL;
    BOOL csv = FALSE, keep = FALSE, bad = FALSE, hot = FALSE, child = FALSE, stop = FALSE;
    BOOL no_shell = FALSE;
    char command[1024];
    int c, i;

    memset(&go, 0, sizeof go);
    while ((c = nb_getopt(argc, argv, "cn:ks:hHqx", &go)) != -1) {
        if (c == 'c')
            csv = TRUE;
        else if (c == 'n')
            create = go.arg;
        else if (c == 'k')
            keep = TRUE;
        else if (c == 's')
            target = go.arg;
        else if (c == 'h')
            hot = TRUE;
        else if (c == 'H')
            child = TRUE;
        else if (c == 'q')
            stop = TRUE;
        else if (c == 'x')
            no_shell = TRUE;
        else
            bad = TRUE;
    }
    if ((no_shell && !hot) || (hot || child || stop ? 1 : 0) + (hot && stop ? 1 : 0) +
                                      (create != NULL) + (target != NULL) + (csv ? 1 : 0) >
                                  1)
        bad = TRUE;
    if ((create != NULL) + (target != NULL) + (csv ? 1 : 0) > 1 || (keep && create == NULL) ||
        (go.index < argc && create == NULL))
        bad = TRUE;
    if (bad) {
        fprintf(stderr, "Usage: desktops [-c]\n"
                        "       desktops -n name [-k] [command]\n"
                        "       desktops -s name\n"
                        "       desktops -h [-x] | -q\n"
                        "  -c  Write CSV.\n"
                        "  -n  Make a desktop, start the command on it and switch to it.\n"
                        "  -k  With -n: do not switch.\n"
                        "  -s  Switch to a desktop.\n"
                        "  -h  Hot keys ALT+1 to ALT+4 for four desktops (-x: no Explorer).\n"
                        "  -q  Stop the hot keys.\n");
        return 2;
    }
    if (nb_is_win9x() || !dk_load()) {
        fprintf(stderr, "desktops: this Windows has no desktops; use the NT family\n");
        return 1;
    }
    if (child)
        return dk_hot_loop();
    if (hot)
        return dk_hot_start(!no_shell);
    if (stop)
        return dk_hot_stop();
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
