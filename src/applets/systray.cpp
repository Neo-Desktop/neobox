/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * systray.cpp - The "systray" applet. Shows the icons of the
 * notification area (the system tray): the tooltip text, the program
 * that owns the icon, and whether the icon is visible or in the
 * overflow area.
 *
 * The functions are the same as those of SysTrayView.
 *
 * Usage: systray [-c]
 *   -c  Write CSV.
 *
 * On Windows XP to Windows 11 21H2, the applet reads the toolbars of
 * the notification area in the Explorer process. Use the 64-bit neobox
 * on 64-bit Windows: a 32-bit process cannot read the memory of a
 * 64-bit Explorer. Windows 11 22H2 and later have no such toolbars;
 * there, the applet shows the icons that Windows keeps in
 * HKCU\Control Panel\NotifyIconSettings. Windows 9x, NT 4.0 and 2000
 * draw the icons without a toolbar, so the applet cannot read them.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>
#include <commctrl.h>

#include "../applet.h"
#include "../lib/nbproc.h"
#include "../lib/nbutil.h"

#define ST_SETTINGS_KEY "Control Panel\\NotifyIconSettings"

/* The part of the tray data that Explorer keeps for each icon. */
struct st_traydata {
    HWND hwnd;
    UINT id;
    UINT callback;
};

typedef LPVOID(WINAPI *st_alloc_fn)(HANDLE, LPVOID, SIZE_T, DWORD, DWORD);
typedef BOOL(WINAPI *st_free_fn)(HANDLE, LPVOID, SIZE_T, DWORD);
typedef BOOL(WINAPI *st_wow64_fn)(HANDLE, PBOOL);

/* The output state. */
static struct {
    BOOL csv;
    int count;
    struct nb_proclist procs;
    BOOL have_procs;
} st;

/*
 * Writes the name of the process pid into buf (size bytes).
 */
static void st_proc_name(DWORD pid, char *buf, size_t size)
{
    DWORD i;

    lstrcpynA(buf, "?", (int)size);
    if (!st.have_procs)
        return;
    for (i = 0; i < st.procs.count; i++)
        if (st.procs.procs[i].pid == pid) {
            nb_proc_display_name(&st.procs.procs[i], buf, size);
            return;
        }
}

/*
 * Writes one icon row.
 */
static void st_row(const char *area, const char *tip, const char *proc, DWORD pid,
                   const char *visible)
{
    char pidtext[16];
    char tipline[512];
    int i;

    /* Tooltips can have line breaks; show them as " | ". */
    for (i = 0; tip[i] && i < (int)sizeof tipline - 4; i++)
        tipline[i] = tip[i] == '\r' || tip[i] == '\n' ? ' ' : tip[i];
    tipline[i] = '\0';
    if (pid != 0)
        sprintf(pidtext, "%lu", (unsigned long)pid);
    else
        pidtext[0] = '\0';
    if (st.csv) {
        nb_csv_field(area, FALSE);
        nb_csv_field(tipline, FALSE);
        nb_csv_field(proc, FALSE);
        nb_csv_field(pidtext, FALSE);
        nb_csv_field(visible, TRUE);
    } else {
        printf("%-9s %-7s %-24.24s %6s  %s\n", area, visible, proc, pidtext, tipline);
    }
    st.count++;
}

/*
 * Reads the icons of one notification-area toolbar tb. area is
 * "tray" or "overflow". Returns FALSE if the applet cannot read the
 * toolbar.
 */
static BOOL st_toolbar(HWND tb, const char *area)
{
    st_alloc_fn valloc = (st_alloc_fn)(void *)nb_proc("kernel32.dll", "VirtualAllocEx");
    st_free_fn vfree = (st_free_fn)(void *)nb_proc("kernel32.dll", "VirtualFreeEx");
    st_wow64_fn wow = (st_wow64_fn)(void *)nb_proc("kernel32.dll", "IsWow64Process");
    DWORD pid = 0;
    HANDLE h;
    BYTE *remote;
    LRESULT count, i;

    if (valloc == NULL || vfree == NULL)
        return FALSE;
    GetWindowThreadProcessId(tb, &pid);
    h = OpenProcess(PROCESS_VM_OPERATION | PROCESS_VM_READ | PROCESS_VM_WRITE |
                        PROCESS_QUERY_INFORMATION,
                    FALSE, pid);
    if (h == NULL)
        return FALSE;
    if (sizeof(void *) == 4 && nb_is_64bit_os() && wow != NULL) {
        BOOL target32 = FALSE;
        if (wow(h, &target32) && !target32) {
            fprintf(stderr, "systray: Explorer is a 64-bit process; use the 64-bit neobox\n");
            CloseHandle(h);
            return FALSE;
        }
    }
    remote = (BYTE *)valloc(h, NULL, 4096, MEM_COMMIT, PAGE_READWRITE);
    if (remote == NULL) {
        CloseHandle(h);
        return FALSE;
    }
    count = SendMessageA(tb, TB_BUTTONCOUNT, 0, 0);
    for (i = 0; i < count; i++) {
        TBBUTTON b;
        struct st_traydata td;
        WCHAR wtip[256];
        char tip[512], proc[MAX_PATH];
        SIZE_T got = 0;
        DWORD owner = 0;
        LRESULT len;

        if (!SendMessageA(tb, TB_GETBUTTON, (WPARAM)i, (LPARAM)remote) ||
            !ReadProcessMemory(h, remote, &b, sizeof b, &got) || got != sizeof b)
            continue;
        memset(&td, 0, sizeof td);
        if (b.dwData != 0)
            ReadProcessMemory(h, (LPCVOID)b.dwData, &td, sizeof td, &got);
        tip[0] = '\0';
        len = SendMessageA(tb, TB_GETBUTTONTEXTW, (WPARAM)b.idCommand, (LPARAM)(remote + 1024));
        if (len > 0 && len < 255 &&
            ReadProcessMemory(h, remote + 1024, wtip, (SIZE_T)(len + 1) * sizeof(WCHAR), &got))
            nb_wide_to_ansi(wtip, (int)len, tip, sizeof tip);
        if (td.hwnd != NULL)
            GetWindowThreadProcessId(td.hwnd, &owner);
        st_proc_name(owner, proc, sizeof proc);
        st_row(area, tip, owner ? proc : "", owner,
               (b.fsState & TBSTATE_HIDDEN) ? "hidden" : "visible");
    }
    vfree(h, remote, 0, MEM_RELEASE);
    CloseHandle(h);
    return TRUE;
}

/*
 * Shows the icons that Windows 11 keeps in the registry. Returns the
 * number of icons.
 */
static int st_settings(void)
{
    HKEY hk;
    DWORD i;
    char sub[128];
    int before = st.count;

    if (RegOpenKeyExA(HKEY_CURRENT_USER, ST_SETTINGS_KEY, 0, KEY_READ, &hk) != ERROR_SUCCESS)
        return 0;
    for (i = 0; RegEnumKeyA(hk, i, sub, sizeof sub) == ERROR_SUCCESS; i++) {
        char path[MAX_PATH * 2], tip[256], key[256];
        DWORD promoted = 0;

        sprintf(key, "%s\\%s", ST_SETTINGS_KEY, sub);
        path[0] = tip[0] = '\0';
        nb_reg_string(HKEY_CURRENT_USER, key, "ExecutablePath", path, sizeof path, 0);
        nb_reg_string(HKEY_CURRENT_USER, key, "InitialTooltip", tip, sizeof tip, 0);
        nb_reg_dword(HKEY_CURRENT_USER, key, "IsPromoted", &promoted, 0);
        st_row("settings", tip, path[0] ? nb_base_name(path) : "", 0,
               promoted ? "visible" : "overflow");
    }
    RegCloseKey(hk);
    return st.count - before;
}

/*
 * Entry function of the "systray" applet.
 */
int nb_applet_systray(int argc, char **argv)
{
    struct nb_getopt go;
    HWND tray, notify, pager, tb, overflow;
    BOOL bad = FALSE, read_any = FALSE;
    int c;

    memset(&go, 0, sizeof go);
    memset(&st, 0, sizeof st);
    while ((c = nb_getopt(argc, argv, "c", &go)) != -1) {
        if (c == 'c')
            st.csv = TRUE;
        else
            bad = TRUE;
    }
    if (bad || go.index < argc) {
        fprintf(stderr, "Usage: systray [-c]\n"
                        "  -c  Write CSV.\n");
        return 2;
    }
    st.have_procs = nb_proc_snapshot(&st.procs, FALSE) == 0;
    if (st.csv)
        printf("\"Area\",\"Tooltip\",\"Process\",\"PID\",\"State\"\n");
    else
        printf("%-9s %-7s %-24s %6s  %s\n", "Area", "State", "Process", "PID", "Tooltip");

    tray = FindWindowA("Shell_TrayWnd", NULL);
    notify = tray ? FindWindowExA(tray, NULL, "TrayNotifyWnd", NULL) : NULL;
    pager = notify ? FindWindowExA(notify, NULL, "SysPager", NULL) : NULL;
    tb = pager ? FindWindowExA(pager, NULL, "ToolbarWindow32", NULL)
               : (notify ? FindWindowExA(notify, NULL, "ToolbarWindow32", NULL) : NULL);
    if (tb != NULL && st_toolbar(tb, "tray"))
        read_any = TRUE;
    overflow = FindWindowA("NotifyIconOverflowWindow", NULL);
    tb = overflow ? FindWindowExA(overflow, NULL, "ToolbarWindow32", NULL) : NULL;
    if (tb != NULL && st_toolbar(tb, "overflow"))
        read_any = TRUE;
    if (st.count == 0 && st_settings() > 0)
        read_any = TRUE;

    if (st.have_procs)
        nb_proc_free(&st.procs);
    if (!read_any) {
        fprintf(stderr, "systray: cannot find the notification area icons on this Windows\n");
        return 1;
    }
    if (!st.csv)
        printf("\n%d icons.\n", st.count);
    return 0;
}
