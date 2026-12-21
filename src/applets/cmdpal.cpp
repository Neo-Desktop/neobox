/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * cmdpal.cpp - The "cmdpal" applet. A launcher that finds neobox
 * applets, Start menu programs, recent Run commands and open windows
 * as you type, as Command Palette of PowerToys does.
 *
 * Usage: cmdpal                   Open the palette now.
 *        cmdpal -r [-k hotkey]    Stay in the notification area. The
 *                                 hot key (Win+Alt+Space) opens it.
 *        cmdpal -l [-n N] text    Write the best N (10) results for the
 *                                 text, without a window.
 *        cmdpal -x                Stop the running copy.
 *
 * Type to filter; the letters must come in the same order (a fuzzy
 * search). UP and DOWN select, ENTER starts the selection, ESC closes.
 * A text that finds nothing runs as a command, as the Run box does.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>
#include <shlobj.h>

#include "../applet.h"
#include "../lib/nbhotkey.h"
#include "../lib/nbresident.h"
#include "../lib/nbutil.h"
#include "../lib/nbwinpos.h"

#define CP_CLASS "neobox.cmdpal.window"
#define CP_MAX_ITEMS 4096
#define CP_SHOWN 12       /* The number of result lines. */
#define CP_HOTKEY 1
#define CP_ID_EDIT 100
#define CP_ID_LIST 101

/* The kinds of items. */
enum cp_kind { CP_APPLET, CP_PROGRAM, CP_HISTORY, CP_WINDOW };

/* One item that the palette can find. */
struct cp_item {
    enum cp_kind kind;     /* The kind. */
    char name[96];         /* The name that the search compares. */
    char detail[MAX_PATH]; /* The path, command or summary. */
    HWND wnd;              /* The window (CP_WINDOW). */
    int score;             /* The score of the last search. */
};

/* The state of the palette. */
static struct {
    struct cp_item items[CP_MAX_ITEMS]; /* All items. */
    int n;                              /* The number of items. */
    int order[CP_MAX_ITEMS];            /* The found items, best first. */
    int found;                          /* The number of found items. */
    HWND wnd, edit, list;               /* The windows. */
    WNDPROC edit_proc;                  /* The original edit procedure. */
    BOOL resident;                      /* The window closes without the end of the loop. */
} cp;

/*
 * Returns the lower case form of an ASCII letter.
 */
static char cp_lower(char c)
{
    return (char)(c >= 'A' && c <= 'Z' ? c + 32 : c);
}

/*
 * Returns the fuzzy score of text for the query q. Returns -1 if
 * text does not have all letters of q in the same order. These score
 * more: a match at the start or at the start of a word, and adjacent
 * letters. A shorter text scores a little more.
 */
static int cp_score(const char *q, const char *text)
{
    int score = 0, run = 0, pos = 0;
    const char *t = text;

    if (*q == '\0')
        return 0;
    for (; *q != '\0'; q++) {
        char c = cp_lower(*q);
        if (c == ' ')
            continue;
        while (*t != '\0' && cp_lower(*t) != c) {
            t++;
            pos++;
            run = 0;
        }
        if (*t == '\0')
            return -1;
        score += 10;
        if (pos == 0)
            score += 30;
        else if (t[-1] == ' ' || t[-1] == '-' || t[-1] == '_' || t[-1] == '.' || t[-1] == '\\')
            score += 20;
        score += run * 8;
        run++;
        t++;
        pos++;
    }
    return score * 100 - (int)strlen(text);
}

/*
 * Adds an item. Returns FALSE if the list is full.
 */
static BOOL cp_add(enum cp_kind kind, const char *name, const char *detail, HWND wnd)
{
    struct cp_item *it;

    if (cp.n >= CP_MAX_ITEMS)
        return FALSE;
    it = &cp.items[cp.n++];
    it->kind = kind;
    lstrcpynA(it->name, name, sizeof it->name);
    lstrcpynA(it->detail, detail, sizeof it->detail);
    it->wnd = wnd;
    it->score = 0;
    return TRUE;
}

/*
 * Adds the .lnk files of a folder and its subfolders as programs.
 */
static void cp_add_links(const char *dir, int depth)
{
    char pattern[MAX_PATH], path[MAX_PATH];
    WIN32_FIND_DATAA fd;
    HANDLE h;

    if (depth > 4)
        return;
    _snprintf(pattern, sizeof pattern, "%s\\*", dir);
    pattern[sizeof pattern - 1] = '\0';
    h = FindFirstFileA(pattern, &fd);
    if (h == INVALID_HANDLE_VALUE)
        return;
    do {
        size_t len = strlen(fd.cFileName);
        if (fd.cFileName[0] == '.')
            continue;
        _snprintf(path, sizeof path, "%s\\%s", dir, fd.cFileName);
        path[sizeof path - 1] = '\0';
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            cp_add_links(path, depth + 1);
        } else if (len > 4 && lstrcmpiA(fd.cFileName + len - 4, ".lnk") == 0) {
            fd.cFileName[len - 4] = '\0';
            cp_add(CP_PROGRAM, fd.cFileName, path, NULL);
        }
    } while (FindNextFileA(h, &fd));
    FindClose(h);
}

/*
 * Adds the programs of a Start menu folder (a CSIDL value).
 */
static void cp_add_start_menu(int csidl)
{
    LPITEMIDLIST pidl = NULL;
    char dir[MAX_PATH];

    if (SHGetSpecialFolderLocation(NULL, csidl, &pidl) != S_OK || pidl == NULL)
        return;
    if (SHGetPathFromIDListA(pidl, dir))
        cp_add_links(dir, 0);
    CoTaskMemFree(pidl);
}

/*
 * Adds the commands of the Run box history (RunMRU).
 */
static void cp_add_history(void)
{
    char order[64], cmd[MAX_PATH], name[2] = {0, 0};
    const char *key = "Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\RunMRU";
    const char *o;

    if (!nb_reg_string(HKEY_CURRENT_USER, key, "MRUList", order, sizeof order, 0))
        return;
    for (o = order; *o != '\0'; o++) {
        size_t len;
        name[0] = *o;
        if (!nb_reg_string(HKEY_CURRENT_USER, key, name, cmd, sizeof cmd, 0))
            continue;
        /* The values end with "\1". */
        len = strlen(cmd);
        if (len >= 2 && cmd[len - 2] == '\\' && cmd[len - 1] == '1')
            cmd[len - 2] = '\0';
        cp_add(CP_HISTORY, cmd, cmd, NULL);
    }
}

/*
 * Makes the item list: applets, windows, history and programs.
 */
static void cp_collect(BOOL windows)
{
    const struct nb_applet *a;

    cp.n = 0;
    for (a = nb_applets; a->name != NULL; a++)
        cp_add(CP_APPLET, a->name, a->summary, NULL);
    if (windows) {
        static HWND wins[256];
        int i, n = nb_app_windows(wins, 256);
        for (i = 0; i < n; i++) {
            char title[96];
            if (wins[i] == cp.wnd)
                continue;
            GetWindowTextA(wins[i], title, sizeof title);
            cp_add(CP_WINDOW, title, "Open window", wins[i]);
        }
    }
    cp_add_history();
    cp_add_start_menu(CSIDL_PROGRAMS);
    cp_add_start_menu(CSIDL_COMMON_PROGRAMS);
}

/*
 * Finds the items for the query q, sorted by score.
 */
static void cp_search(const char *q)
{
    int i, j;

    cp.found = 0;
    for (i = 0; i < cp.n; i++) {
        int s = cp_score(q, cp.items[i].name);
        if (s < 0)
            continue;
        cp.items[i].score = s;
        /* Insertion keeps the list sorted; few items match a real query. */
        for (j = cp.found; j > 0 && cp.items[cp.order[j - 1]].score < s; j--)
            cp.order[j] = cp.order[j - 1];
        cp.order[j] = i;
        cp.found++;
    }
}

/*
 * Returns the text of an item kind.
 */
static const char *cp_kind_text(enum cp_kind k)
{
    switch (k) {
    case CP_APPLET: return "applet";
    case CP_PROGRAM: return "program";
    case CP_HISTORY: return "history";
    default: return "window";
    }
}

/*
 * Starts an item: runs the applet in a new console, opens the program
 * or the command, or activates the window. Returns FALSE on failure.
 */
static BOOL cp_start(const struct cp_item *it)
{
    char exe[MAX_PATH], cmd[MAX_PATH + 128];
    STARTUPINFOA si;
    PROCESS_INFORMATION pi;

    switch (it->kind) {
    case CP_APPLET:
        GetModuleFileNameA(NULL, exe, sizeof exe);
        _snprintf(cmd, sizeof cmd, "\"%s\" %s", exe, it->name);
        cmd[sizeof cmd - 1] = '\0';
        memset(&si, 0, sizeof si);
        si.cb = sizeof si;
        if (!CreateProcessA(exe, cmd, NULL, NULL, FALSE, CREATE_NEW_CONSOLE, NULL, NULL, &si, &pi))
            return FALSE;
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        return TRUE;
    case CP_WINDOW:
        if (IsIconic(it->wnd))
            ShowWindow(it->wnd, SW_RESTORE);
        return SetForegroundWindow(it->wnd);
    default:
        return (INT_PTR)ShellExecuteA(NULL, "open", it->detail, NULL, NULL, SW_SHOWNORMAL) > 32;
    }
}

/*
 * Runs a text that found no item, as the Run box does: the first word
 * is the program, the rest its parameters.
 */
static BOOL cp_run_text(const char *text)
{
    char file[MAX_PATH];
    const char *args = NULL, *p = text;
    size_t n = 0;

    if (*p == '"') {
        p++;
        while (*p != '\0' && *p != '"' && n < sizeof file - 1)
            file[n++] = *p++;
        if (*p == '"')
            p++;
    } else {
        while (*p != '\0' && *p != ' ' && n < sizeof file - 1)
            file[n++] = *p++;
    }
    file[n] = '\0';
    while (*p == ' ')
        p++;
    if (*p != '\0')
        args = p;
    return (INT_PTR)ShellExecuteA(NULL, "open", file, args, NULL, SW_SHOWNORMAL) > 32;
}

/*
 * Fills the result list for the text of the edit box.
 */
static void cp_refresh(void)
{
    char q[256], line[MAX_PATH + 128];
    int i;

    GetWindowTextA(cp.edit, q, sizeof q);
    cp_search(q);
    SendMessageA(cp.list, WM_SETREDRAW, FALSE, 0);
    SendMessageA(cp.list, LB_RESETCONTENT, 0, 0);
    for (i = 0; i < cp.found && i < 200; i++) {
        const struct cp_item *it = &cp.items[cp.order[i]];
        _snprintf(line, sizeof line, "%s\t%s  -  %s", cp_kind_text(it->kind), it->name, it->detail);
        line[sizeof line - 1] = '\0';
        SendMessageA(cp.list, LB_ADDSTRING, 0, (LPARAM)line);
    }
    SendMessageA(cp.list, LB_SETCURSEL, 0, 0);
    SendMessageA(cp.list, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(cp.list, NULL, TRUE);
}

/*
 * Starts the selection, or runs the text if the search finds nothing. Closes
 * the palette on success.
 */
static void cp_enter(void)
{
    int sel = (int)SendMessageA(cp.list, LB_GETCURSEL, 0, 0);
    char q[256];
    BOOL ok;

    GetWindowTextA(cp.edit, q, sizeof q);
    if (sel >= 0 && sel < cp.found)
        ok = cp_start(&cp.items[cp.order[sel]]);
    else
        ok = q[0] != '\0' && cp_run_text(q);
    if (ok)
        DestroyWindow(cp.wnd);
    else
        MessageBeep(MB_ICONEXCLAMATION);
}

/*
 * Subclass procedure of the edit box: UP, DOWN, ENTER and ESC.
 */
static LRESULT CALLBACK cp_edit_sub(HWND wnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_KEYDOWN && (wp == VK_UP || wp == VK_DOWN)) {
        int sel = (int)SendMessageA(cp.list, LB_GETCURSEL, 0, 0) + (wp == VK_UP ? -1 : 1);
        int count = (int)SendMessageA(cp.list, LB_GETCOUNT, 0, 0);
        if (sel >= 0 && sel < count)
            SendMessageA(cp.list, LB_SETCURSEL, (WPARAM)sel, 0);
        return 0;
    }
    if (msg == WM_CHAR && (wp == '\r' || wp == 27)) {
        if (wp == '\r')
            cp_enter();
        else
            DestroyWindow(cp.wnd);
        return 0;
    }
    return CallWindowProcA(cp.edit_proc, wnd, msg, wp, lp);
}

/*
 * Window procedure of the palette.
 */
static LRESULT CALLBACK cp_proc(HWND wnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_COMMAND:
        if (LOWORD(wp) == CP_ID_EDIT && HIWORD(wp) == EN_CHANGE)
            cp_refresh();
        else if (LOWORD(wp) == CP_ID_LIST && HIWORD(wp) == LBN_DBLCLK)
            cp_enter();
        return 0;
    case WM_ACTIVATE:
        if (LOWORD(wp) == WA_INACTIVE)
            DestroyWindow(wnd);
        else
            SetFocus(cp.edit);
        return 0;
    case WM_DESTROY:
        cp.wnd = NULL;
        if (!cp.resident)
            PostQuitMessage(0);
        return 0;
    default:
        return DefWindowProcA(wnd, msg, wp, lp);
    }
}

/*
 * Opens the palette in the upper middle of the primary screen.
 * Returns FALSE on failure.
 */
static BOOL cp_open(void)
{
    WNDCLASSA wc;
    HFONT font;
    int sw = GetSystemMetrics(SM_CXSCREEN), w = sw > 900 ? 720 : sw - 40, line = 22;
    int tabs = 60;

    if (cp.wnd != NULL) {
        SetForegroundWindow(cp.wnd);
        return TRUE;
    }
    memset(&wc, 0, sizeof wc);
    wc.lpfnWndProc = cp_proc;
    wc.hInstance = GetModuleHandleA(NULL);
    wc.hCursor = LoadCursorA(NULL, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    wc.lpszClassName = CP_CLASS;
    RegisterClassA(&wc);
    cp.wnd = CreateWindowExA(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, CP_CLASS, "Command Palette",
                             WS_POPUP | WS_BORDER, (sw - w) / 2, GetSystemMetrics(SM_CYSCREEN) / 6,
                             w, line * (CP_SHOWN + 2) + 16, NULL, NULL, wc.hInstance, NULL);
    if (cp.wnd == NULL)
        return FALSE;
    font = (HFONT)GetStockObject(DEFAULT_GUI_FONT);
    cp.edit = CreateWindowExA(WS_EX_CLIENTEDGE, "EDIT", "", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
                              6, 6, w - 14, line + 4, cp.wnd, (HMENU)CP_ID_EDIT, wc.hInstance, NULL);
    cp.list = CreateWindowExA(0, "LISTBOX", "",
                              WS_CHILD | WS_VISIBLE | WS_VSCROLL | LBS_NOTIFY | LBS_USETABSTOPS |
                                  LBS_NOINTEGRALHEIGHT,
                              6, line + 14, w - 14, line * CP_SHOWN, cp.wnd, (HMENU)CP_ID_LIST,
                              wc.hInstance, NULL);
    SendMessageA(cp.edit, WM_SETFONT, (WPARAM)font, 0);
    SendMessageA(cp.list, WM_SETFONT, (WPARAM)font, 0);
    SendMessageA(cp.list, LB_SETTABSTOPS, 1, (LPARAM)&tabs);
    cp.edit_proc = (WNDPROC)SetWindowLongPtrA(cp.edit, GWLP_WNDPROC, (LONG_PTR)cp_edit_sub);
    cp_collect(TRUE);
    cp_refresh();
    ShowWindow(cp.wnd, SW_SHOW);
    SetForegroundWindow(cp.wnd);
    SetFocus(cp.edit);
    return TRUE;
}

/* The resident cmdpal applet. */
class cp_app final : public nb_resident {
public:
    /*
     * Makes the applet for the hot key text key.
     */
    explicit cp_app(const char *key) : nb_resident("cmdpal"), hotkey(key) {}

protected:
    /*
     * Registers the hot key.
     */
    BOOL on_start(void) override { return nb_hotkey_register(wnd_, CP_HOTKEY, hotkey, "cmdpal"); }

    /*
     * Opens the palette for the hot key.
     */
    void on_hotkey(int id) override
    {
        if (id == CP_HOTKEY)
            cp_open();
    }

private:
    const char *hotkey; /* The hot key text. */
};

/*
 * Writes the usage text and returns 2.
 */
static int cp_usage(void)
{
    fprintf(stderr, "Usage: cmdpal\n"
                    "       cmdpal -r [-k hotkey]\n"
                    "       cmdpal -l [-n N] text\n"
                    "       cmdpal -x\n");
    return 2;
}

/*
 * Entry function of the "cmdpal" applet.
 */
int nb_applet_cmdpal(int argc, char **argv)
{
    struct nb_getopt go;
    const char *key = "Win+Alt+Space";
    unsigned long count = 10;
    BOOL list = FALSE, resident = FALSE;
    int c, i;

    if (argc == 2 && strcmp(argv[1], "-x") == 0)
        return nb_resident::stop("cmdpal");
    memset(&go, 0, sizeof go);
    while ((c = nb_getopt(argc, argv, "lrk:n:", &go)) != -1) {
        switch (c) {
        case 'l': list = TRUE; break;
        case 'r': resident = TRUE; break;
        case 'k': key = go.arg; break;
        case 'n':
            if (!nb_parse_ulong(go.arg, &count) || count == 0)
                return cp_usage();
            break;
        default: return cp_usage();
        }
    }
    if ((list && (resident || go.index + 1 != argc)) || (!list && go.index != argc))
        return cp_usage();
    if (list) {
        cp_collect(FALSE);
        cp_search(argv[go.index]);
        for (i = 0; i < cp.found && (unsigned long)i < count; i++) {
            const struct cp_item *it = &cp.items[cp.order[i]];
            printf("%-8s %-24s %s\n", cp_kind_text(it->kind), it->name, it->detail);
        }
        return cp.found > 0 ? 0 : 1;
    }
    if (resident) {
        cp.resident = TRUE;
        cp_app app(key);
        return app.run("neobox cmdpal (Win+Alt+Space)");
    }
    if (!cp_open()) {
        fprintf(stderr, "cmdpal: cannot open the window\n");
        return 1;
    }
    nb_message_loop();
    return 0;
}
