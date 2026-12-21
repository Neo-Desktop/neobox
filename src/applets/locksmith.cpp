/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * locksmith.cpp - The "locksmith" applet. Shows which processes use a
 * file or the files of a folder, and can end them, as File Locksmith
 * of PowerToys does.
 *
 * Usage: locksmith [-g] PATH...      Show the processes.
 *        locksmith -k [-y] PATH...   End the processes (asks first).
 *
 * -g shows the processes in a window with "End process" and
 * "Refresh" buttons. A folder includes its files and subfolders (up to
 * 10000 files).
 *
 * The applet uses the Restart Manager of Windows Vista and later, the
 * same function that File Locksmith uses. On older NT versions, use
 * "handle" (it reads the handle table).
 * The exit code is 0 if a process uses the files, 1 if none does.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbscreen.h"
#include "../lib/nbutil.h"

#define LS_MAX_FILES 10000
#define LS_MAX_PROCS 256
#define LS_CLASS "neobox.locksmith.window"
#define LS_ID_LIST 100
#define LS_ID_END 101
#define LS_ID_REFRESH 102

/* RM_PROCESS_INFO of the Restart Manager. */
struct ls_rm_info {
    DWORD pid;                /* RM_UNIQUE_PROCESS.dwProcessId. */
    FILETIME start;           /* RM_UNIQUE_PROCESS.ProcessStartTime. */
    WCHAR app[256];           /* The application name. */
    WCHAR service[64];        /* The service short name. */
    int type;                 /* RM_APP_TYPE. */
    ULONG status;             /* The application status. */
    DWORD session;            /* The Terminal Services session. */
    BOOL restartable;         /* The application can restart. */
};

typedef DWORD(WINAPI *ls_start_fn)(DWORD *, DWORD, WCHAR *);
typedef DWORD(WINAPI *ls_register_fn)(DWORD, UINT, const WCHAR **, UINT, void *, UINT,
                                      const WCHAR **);
typedef DWORD(WINAPI *ls_list_fn)(DWORD, UINT *, UINT *, struct ls_rm_info *, DWORD *);
typedef DWORD(WINAPI *ls_end_fn)(DWORD);

/* The state of the applet. */
static struct {
    ls_start_fn start;          /* RmStartSession. */
    ls_register_fn reg;         /* RmRegisterResources. */
    ls_list_fn list;            /* RmGetList. */
    ls_end_fn end;              /* RmEndSession. */
    WCHAR *files[LS_MAX_FILES]; /* The files to check (nb_alloc). */
    UINT nfiles;                /* The number of files. */
    struct ls_rm_info procs[LS_MAX_PROCS]; /* The processes of the last check. */
    UINT nprocs;                /* The number of processes. */
    HWND list_wnd;              /* The list box of the window. */
} ls;

/*
 * Loads the Restart Manager functions. Returns FALSE before Vista.
 */
static BOOL ls_load(void)
{
    ls.start = (ls_start_fn)(void *)nb_proc("rstrtmgr.dll", "RmStartSession");
    ls.reg = (ls_register_fn)(void *)nb_proc("rstrtmgr.dll", "RmRegisterResources");
    ls.list = (ls_list_fn)(void *)nb_proc("rstrtmgr.dll", "RmGetList");
    ls.end = (ls_end_fn)(void *)nb_proc("rstrtmgr.dll", "RmEndSession");
    return ls.start != NULL && ls.reg != NULL && ls.list != NULL && ls.end != NULL;
}

/*
 * Adds a file, or the files of a folder and its subfolders.
 */
static void ls_add(const char *path)
{
    DWORD attr = GetFileAttributesA(path);

    if (attr == INVALID_FILE_ATTRIBUTES || ls.nfiles >= LS_MAX_FILES)
        return;
    if (attr & FILE_ATTRIBUTE_DIRECTORY) {
        char pattern[MAX_PATH], child[MAX_PATH];
        WIN32_FIND_DATAA fd;
        HANDLE h;
        _snprintf(pattern, sizeof pattern, "%s\\*", path);
        pattern[sizeof pattern - 1] = '\0';
        h = FindFirstFileA(pattern, &fd);
        if (h == INVALID_HANDLE_VALUE)
            return;
        do {
            if (strcmp(fd.cFileName, ".") == 0 || strcmp(fd.cFileName, "..") == 0)
                continue;
            _snprintf(child, sizeof child, "%s\\%s", path, fd.cFileName);
            child[sizeof child - 1] = '\0';
            ls_add(child);
        } while (ls.nfiles < LS_MAX_FILES && FindNextFileA(h, &fd));
        FindClose(h);
    } else {
        char full[MAX_PATH];
        int n;
        WCHAR *w;
        GetFullPathNameA(path, sizeof full, full, NULL);
        n = MultiByteToWideChar(CP_ACP, 0, full, -1, NULL, 0);
        w = n > 0 ? (WCHAR *)nb_alloc((size_t)n * sizeof(WCHAR)) : NULL;
        if (w == NULL)
            return;
        MultiByteToWideChar(CP_ACP, 0, full, -1, w, n);
        ls.files[ls.nfiles++] = w;
    }
}

/*
 * Asks the Restart Manager for the processes that use the files.
 * Returns NO_ERROR or an error code.
 */
static DWORD ls_check(void)
{
    WCHAR key[40];
    DWORD session, err, reasons = 0;
    UINT needed = 0, count = LS_MAX_PROCS;

    ls.nprocs = 0;
    err = ls.start(&session, 0, key);
    if (err != NO_ERROR)
        return err;
    err = ls.reg(session, ls.nfiles, (const WCHAR **)ls.files, 0, NULL, 0, NULL);
    if (err == NO_ERROR) {
        err = ls.list(session, &needed, &count, ls.procs, &reasons);
        if (err == NO_ERROR || err == ERROR_MORE_DATA) {
            ls.nprocs = count < LS_MAX_PROCS ? count : LS_MAX_PROCS;
            err = NO_ERROR;
        }
    }
    ls.end(session);
    return err;
}

/*
 * Writes the line of process i into buf.
 */
static void ls_line(UINT i, char *buf, size_t size)
{
    char app[256], svc[64];

    nb_wide_to_ansi(ls.procs[i].app, lstrlenW(ls.procs[i].app), app, sizeof app);
    nb_wide_to_ansi(ls.procs[i].service, lstrlenW(ls.procs[i].service), svc, sizeof svc);
    _snprintf(buf, size, "%6lu  %s%s%s%s", (unsigned long)ls.procs[i].pid, app,
              svc[0] != '\0' ? " (service " : "", svc, svc[0] != '\0' ? ")" : "");
    buf[size - 1] = '\0';
}

/*
 * Ends process i if it is still the same process (the same start
 * time). Returns NO_ERROR or an error code.
 */
static DWORD ls_kill(UINT i)
{
    HANDLE h = OpenProcess(PROCESS_TERMINATE | PROCESS_QUERY_INFORMATION, FALSE, ls.procs[i].pid);
    FILETIME c, e, k, u;
    DWORD err = NO_ERROR;

    if (h == NULL)
        return GetLastError();
    if (!GetProcessTimes(h, &c, &e, &k, &u) || CompareFileTime(&c, &ls.procs[i].start) != 0)
        err = ERROR_NOT_FOUND;
    else if (!TerminateProcess(h, 1))
        err = GetLastError();
    CloseHandle(h);
    return err;
}

/*
 * Fills the list box of the window with the processes.
 */
static void ls_fill(void)
{
    char line[400];
    UINT i;

    ls_check();
    SendMessageA(ls.list_wnd, LB_RESETCONTENT, 0, 0);
    for (i = 0; i < ls.nprocs; i++) {
        ls_line(i, line, sizeof line);
        SendMessageA(ls.list_wnd, LB_ADDSTRING, 0, (LPARAM)line);
    }
    if (ls.nprocs == 0)
        SendMessageA(ls.list_wnd, LB_ADDSTRING, 0, (LPARAM) "No process uses the files.");
}

/*
 * Window procedure of the locksmith window.
 */
static LRESULT CALLBACK ls_proc(HWND wnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_SIZE:
        MoveWindow(ls.list_wnd, 8, 8, LOWORD(lp) - 16, HIWORD(lp) - 52, TRUE);
        MoveWindow(GetDlgItem(wnd, LS_ID_END), 8, HIWORD(lp) - 36, 120, 28, TRUE);
        MoveWindow(GetDlgItem(wnd, LS_ID_REFRESH), 136, HIWORD(lp) - 36, 100, 28, TRUE);
        return 0;
    case WM_COMMAND:
        if (LOWORD(wp) == LS_ID_REFRESH) {
            ls_fill();
        } else if (LOWORD(wp) == LS_ID_END) {
            int sel = (int)SendMessageA(ls.list_wnd, LB_GETCURSEL, 0, 0);
            char q[512], line[400];
            if (sel < 0 || (UINT)sel >= ls.nprocs)
                return 0;
            ls_line((UINT)sel, line, sizeof line);
            _snprintf(q, sizeof q, "End this process? Unsaved data is lost.\n\n%s", line);
            q[sizeof q - 1] = '\0';
            if (MessageBoxA(wnd, q, "File Locksmith", MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) ==
                IDYES) {
                DWORD err = ls_kill((UINT)sel);
                if (err != NO_ERROR) {
                    char msgtext[256];
                    FormatMessageA(FORMAT_MESSAGE_FROM_SYSTEM, NULL, err, 0, msgtext, sizeof msgtext,
                                   NULL);
                    MessageBoxA(wnd, msgtext, "File Locksmith", MB_OK | MB_ICONERROR);
                }
                Sleep(200);
                ls_fill();
            }
        }
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcA(wnd, msg, wp, lp);
}

/*
 * Opens the window. Returns the exit code.
 */
static int ls_window(void)
{
    WNDCLASSA wc;
    HWND wnd;
    HFONT font = (HFONT)GetStockObject(DEFAULT_GUI_FONT);

    memset(&wc, 0, sizeof wc);
    wc.lpfnWndProc = ls_proc;
    wc.hInstance = GetModuleHandleA(NULL);
    wc.hCursor = LoadCursorA(NULL, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    wc.lpszClassName = LS_CLASS;
    RegisterClassA(&wc);
    wnd = CreateWindowExA(0, LS_CLASS, "File Locksmith", WS_OVERLAPPEDWINDOW, CW_USEDEFAULT,
                          CW_USEDEFAULT, 560, 360, NULL, NULL, wc.hInstance, NULL);
    if (wnd == NULL)
        return 1;
    ls.list_wnd = CreateWindowExA(WS_EX_CLIENTEDGE, "LISTBOX", "",
                                  WS_CHILD | WS_VISIBLE | WS_VSCROLL | LBS_NOINTEGRALHEIGHT, 0, 0, 0,
                                  0, wnd, (HMENU)LS_ID_LIST, wc.hInstance, NULL);
    SendMessageA(ls.list_wnd, WM_SETFONT, (WPARAM)font, 0);
    SendMessageA(CreateWindowA("BUTTON", "&End process", WS_CHILD | WS_VISIBLE, 0, 0, 0, 0, wnd,
                               (HMENU)LS_ID_END, wc.hInstance, NULL),
                 WM_SETFONT, (WPARAM)font, 0);
    SendMessageA(CreateWindowA("BUTTON", "&Refresh", WS_CHILD | WS_VISIBLE, 0, 0, 0, 0, wnd,
                               (HMENU)LS_ID_REFRESH, wc.hInstance, NULL),
                 WM_SETFONT, (WPARAM)font, 0);
    ls_fill();
    ShowWindow(wnd, SW_SHOW);
    {
        RECT r;
        GetClientRect(wnd, &r);
        SendMessageA(wnd, WM_SIZE, 0, MAKELPARAM(r.right, r.bottom));
    }
    nb_message_loop();
    return 0;
}

/*
 * Entry function of the "locksmith" applet.
 */
int nb_applet_locksmith(int argc, char **argv)
{
    struct nb_getopt go;
    BOOL gui = FALSE, kill = FALSE, yes = FALSE;
    char line[400];
    DWORD err;
    UINT i;
    int c, rc;

    memset(&go, 0, sizeof go);
    memset(&ls, 0, sizeof ls);
    while ((c = nb_getopt(argc, argv, "gky", &go)) != -1) {
        switch (c) {
        case 'g': gui = TRUE; break;
        case 'k': kill = TRUE; break;
        case 'y': yes = TRUE; break;
        default: go.index = argc + 1; break;
        }
    }
    if (go.index >= argc || (gui && kill) || (yes && !kill)) {
        fprintf(stderr, "Usage: locksmith [-g] PATH...\n"
                        "       locksmith -k [-y] PATH...\n");
        return 2;
    }
    if (!ls_load()) {
        fprintf(stderr, "locksmith: needs the Restart Manager (Windows Vista or later); "
                        "use \"handle\" on older versions\n");
        return 1;
    }
    for (; go.index < argc; go.index++) {
        if (GetFileAttributesA(argv[go.index]) == INVALID_FILE_ATTRIBUTES) {
            nb_win_error("locksmith", argv[go.index], GetLastError());
            return 1;
        }
        ls_add(argv[go.index]);
    }
    if (gui) {
        rc = ls_window();
    } else if ((err = ls_check()) != NO_ERROR) {
        nb_win_error("locksmith", "the Restart Manager failed", err);
        rc = 1;
    } else {
        for (i = 0; i < ls.nprocs; i++) {
            ls_line(i, line, sizeof line);
            printf("%s\n", line);
        }
        rc = ls.nprocs > 0 ? 0 : 1;
        if (ls.nprocs == 0)
            printf("No process uses the files.\n");
        if (kill && ls.nprocs > 0) {
            printf("End these processes? Unsaved data is lost.\n");
            if (!yes && !nb_confirm_yes()) {
                rc = 1;
            } else {
                for (i = 0; i < ls.nprocs; i++) {
                    err = ls_kill(i);
                    if (err != NO_ERROR) {
                        ls_line(i, line, sizeof line);
                        nb_win_error("locksmith", line, err);
                        rc = 1;
                    }
                }
            }
        }
    }
    for (i = 0; i < ls.nfiles; i++)
        nb_free(ls.files[i]);
    return rc;
}
