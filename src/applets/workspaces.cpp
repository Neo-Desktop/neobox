/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * workspaces.cpp - The "workspaces" applet. Records the programs and
 * the window positions of the desktop, and opens them again, as
 * Workspaces of PowerToys does.
 *
 * Usage: workspaces save NAME
 *        workspaces open [-n] [-t seconds] NAME
 *        workspaces list
 *        workspaces show NAME
 *        workspaces delete NAME
 *
 * The workspaces are sections of workspaces.ini. Each window is one
 * line "winN=program|class|show|left,top,right,bottom|title". "open"
 * uses a window of the program that is open and not used yet, or it
 * starts the program and waits for its window. Then it gives the
 * window its position. -n shows what "open" does and changes nothing.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbresident.h"
#include "../lib/nbutil.h"
#include "../lib/nbwinpos.h"

#define WS_MAX 128 /* The largest number of windows in a workspace. */

/* One window of a workspace. */
struct ws_entry {
    char exe[MAX_PATH]; /* The program path. */
    char cls[64];       /* The window class. */
    UINT show;          /* The show state: SW_SHOWNORMAL, SW_SHOWMAXIMIZED or SW_SHOWMINIMIZED. */
    RECT rect;          /* The normal rectangle. */
    char title[128];    /* The title, for the user only. */
};

/*
 * Writes the path of workspaces.ini into buf.
 */
static void ws_ini(char *buf, size_t size)
{
    nb_config_path("workspaces.ini", buf, size);
}

/*
 * Copies the next field of a "|" list from *p into out (size bytes)
 * and moves *p past it.
 */
static void ws_field(const char **p, char *out, size_t size)
{
    size_t n = 0;

    while (**p != '\0' && **p != '|') {
        if (n + 1 < size)
            out[n++] = **p;
        (*p)++;
    }
    out[n] = '\0';
    if (**p == '|')
        (*p)++;
}

/*
 * Reads one "winN" line into e. Returns FALSE if the line is not
 * correct.
 */
static BOOL ws_parse(const char *line, struct ws_entry *e)
{
    char show[16], rect[64];
    long v[4];
    char *q;
    int k;

    memset(e, 0, sizeof *e);
    ws_field(&line, e->exe, sizeof e->exe);
    ws_field(&line, e->cls, sizeof e->cls);
    ws_field(&line, show, sizeof show);
    ws_field(&line, rect, sizeof rect);
    ws_field(&line, e->title, sizeof e->title);
    e->show = (UINT)atoi(show);
    q = rect;
    for (k = 0; k < 4; k++) {
        v[k] = strtol(q, &q, 10);
        if (k < 3 && *q++ != ',')
            return FALSE;
    }
    SetRect(&e->rect, (int)v[0], (int)v[1], (int)v[2], (int)v[3]);
    return e->exe[0] != '\0' && v[2] > v[0] && v[3] > v[1];
}

/*
 * Reads the windows of the workspace name into list (WS_MAX items).
 * Returns the number of windows; 0 if the workspace does not exist.
 */
static int ws_load(const char *name, struct ws_entry *list)
{
    char ini[MAX_PATH], key[16], line[MAX_PATH + 256];
    int i, n = 0;

    ws_ini(ini, sizeof ini);
    for (i = 1; i <= WS_MAX; i++) {
        wsprintfA(key, "win%d", i);
        if (GetPrivateProfileStringA(name, key, "", line, sizeof line, ini) == 0)
            break;
        if (ws_parse(line, &list[n]))
            n++;
    }
    return n;
}

/*
 * Records the application windows in the section name.
 */
static int ws_save(const char *name)
{
    static HWND wins[WS_MAX];
    char ini[MAX_PATH], key[16], line[MAX_PATH + 256];
    int i, n = nb_app_windows(wins, WS_MAX), saved = 0;

    ws_ini(ini, sizeof ini);
    WritePrivateProfileStringA(name, NULL, NULL, ini);
    /* The bottom window first, so that "open" gives the same Z order. */
    for (i = n - 1; i >= 0; i--) {
        struct nb_winpos p;
        const RECT *r;
        size_t k;
        if (!nb_winpos_get(wins[i], &p) || p.exe[0] == '\0')
            continue;
        for (k = 0; p.title[k] != '\0'; k++)
            if (p.title[k] == '|')
                p.title[k] = '/';
        r = &p.place.rcNormalPosition;
        _snprintf(line, sizeof line, "%s|%s|%u|%ld,%ld,%ld,%ld|%s", p.exe, p.cls,
                  p.place.showCmd, (long)r->left, (long)r->top, (long)r->right,
                  (long)r->bottom, p.title);
        line[sizeof line - 1] = '\0';
        wsprintfA(key, "win%d", ++saved);
        WritePrivateProfileStringA(name, key, line, ini);
    }
    if (saved == 0) {
        WritePrivateProfileStringA(name, "empty", "1", ini);
        fprintf(stderr, "workspaces: no application window was found\n");
    }
    printf("Saved %d windows in \"%s\" (%s).\n", saved, name, ini);
    return 0;
}

/*
 * Shows the names of the workspaces.
 */
static int ws_list(void)
{
    char ini[MAX_PATH], names[8192];
    const char *p;
    DWORD n;

    ws_ini(ini, sizeof ini);
    n = GetPrivateProfileSectionNamesA(names, sizeof names, ini);
    if (n == 0)
        printf("There are no workspaces in %s.\n", ini);
    for (p = names; n > 0 && *p != '\0'; p += strlen(p) + 1) {
        static struct ws_entry list[WS_MAX];
        printf("%-24s %d windows\n", p, ws_load(p, list));
    }
    return 0;
}

/*
 * Returns the text of a show state.
 */
static const char *ws_show_text(UINT show)
{
    if (show == SW_SHOWMAXIMIZED)
        return "maximized";
    if (show == SW_SHOWMINIMIZED || show == SW_MINIMIZE)
        return "minimized";
    return "normal";
}

/*
 * Shows the windows of the workspace name. Returns 1 if it does not
 * exist.
 */
static int ws_show(const char *name)
{
    static struct ws_entry list[WS_MAX];
    int i, n = ws_load(name, list);

    if (n == 0) {
        fprintf(stderr, "workspaces: \"%s\" has no windows\n", name);
        return 1;
    }
    for (i = 0; i < n; i++)
        printf("%2d  %-9s %ld,%ld %ldx%ld  %s  \"%s\"\n", i + 1, ws_show_text(list[i].show),
               (long)list[i].rect.left, (long)list[i].rect.top,
               (long)(list[i].rect.right - list[i].rect.left),
               (long)(list[i].rect.bottom - list[i].rect.top), list[i].exe, list[i].title);
    return 0;
}

/*
 * Returns an open application window of the program exe with the
 * class cls that is not in used (n items), or NULL.
 */
static HWND ws_find(const struct ws_entry *e, const HWND *used, int n)
{
    static HWND wins[512];
    int i, j, count = nb_app_windows(wins, 512);

    for (i = 0; i < count; i++) {
        struct nb_winpos p;
        BOOL taken = FALSE;
        for (j = 0; j < n; j++)
            if (used[j] == wins[i])
                taken = TRUE;
        if (taken || !nb_winpos_get(wins[i], &p))
            continue;
        if (lstrcmpiA(p.exe, e->exe) == 0 && (e->cls[0] == '\0' || strcmp(p.cls, e->cls) == 0))
            return wins[i];
    }
    return NULL;
}

/*
 * Starts the program of e and waits up to wait_ms for its window.
 * Returns the window, or NULL.
 */
static HWND ws_start(const struct ws_entry *e, const HWND *used, int n, DWORD wait_ms)
{
    char cmd[MAX_PATH + 4];
    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    DWORD start = GetTickCount();
    HWND w = NULL;

    memset(&si, 0, sizeof si);
    si.cb = sizeof si;
    _snprintf(cmd, sizeof cmd, "\"%s\"", e->exe);
    cmd[sizeof cmd - 1] = '\0';
    if (!CreateProcessA(e->exe, cmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) {
        nb_win_error("workspaces", e->exe, GetLastError());
        return NULL;
    }
    WaitForInputIdle(pi.hProcess, wait_ms);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    while (w == NULL && GetTickCount() - start < wait_ms) {
        w = ws_find(e, used, n);
        if (w == NULL)
            Sleep(100);
    }
    return w;
}

/*
 * Opens the workspace name. dry only shows the steps. Returns 0, or 1
 * if a window was not found or did not move.
 */
static int ws_open(const char *name, BOOL dry, DWORD wait_ms)
{
    static struct ws_entry list[WS_MAX];
    static HWND used[WS_MAX];
    int i, n = ws_load(name, list), rc = 0;

    if (n == 0) {
        fprintf(stderr, "workspaces: \"%s\" has no windows\n", name);
        return 1;
    }
    for (i = 0; i < n; i++) {
        struct nb_winpos p;
        HWND w = ws_find(&list[i], used, i);
        const char *how = "move";
        if (w == NULL) {
            how = "start";
            if (!dry)
                w = ws_start(&list[i], used, i, wait_ms);
        }
        printf("%s %s \"%s\"\n", dry ? (w == NULL ? "would start" : "would move") : how,
               list[i].exe, list[i].title);
        used[i] = w;
        if (dry)
            continue;
        if (w == NULL) {
            fprintf(stderr, "workspaces: no window of %s was found\n", list[i].exe);
            rc = 1;
            continue;
        }
        memset(&p, 0, sizeof p);
        p.place.rcNormalPosition = list[i].rect;
        p.place.showCmd = list[i].show;
        if (!nb_winpos_apply(w, &p)) {
            nb_win_error("workspaces", "cannot move the window", GetLastError());
            rc = 1;
        }
        SetWindowPos(w, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }
    return rc;
}

/*
 * Removes the workspace name.
 */
static int ws_delete(const char *name)
{
    char ini[MAX_PATH], buf[8];

    ws_ini(ini, sizeof ini);
    if (GetPrivateProfileSectionA(name, buf, sizeof buf, ini) == 0) {
        fprintf(stderr, "workspaces: \"%s\" does not exist\n", name);
        return 1;
    }
    WritePrivateProfileStringA(name, NULL, NULL, ini);
    return 0;
}

/*
 * Writes the usage text and returns 2.
 */
static int ws_usage(void)
{
    fprintf(stderr, "Usage: workspaces save NAME\n"
                    "       workspaces open [-n] [-t seconds] NAME\n"
                    "       workspaces list\n"
                    "       workspaces show NAME\n"
                    "       workspaces delete NAME\n");
    return 2;
}

/*
 * Entry function of the "workspaces" applet.
 */
int nb_applet_workspaces(int argc, char **argv)
{
    struct nb_getopt go;
    unsigned long secs = 20;
    BOOL dry = FALSE;
    const char *cmd;
    int c;

    if (argc < 2)
        return ws_usage();
    cmd = argv[1];
    if (strcmp(cmd, "list") == 0)
        return argc == 2 ? ws_list() : ws_usage();
    memset(&go, 0, sizeof go);
    while ((c = nb_getopt(argc - 1, argv + 1, "nt:", &go)) != -1) {
        if (c == 'n')
            dry = TRUE;
        else if (c == 't' && nb_parse_ulong(go.arg, &secs) && secs <= 600)
            ;
        else
            return ws_usage();
    }
    go.index++;
    if (go.index + 1 != argc || argv[go.index][0] == '\0' || strchr(argv[go.index], ']') != NULL)
        return ws_usage();
    if (strcmp(cmd, "save") == 0)
        return ws_save(argv[go.index]);
    if (strcmp(cmd, "open") == 0)
        return ws_open(argv[go.index], dry, secs * 1000);
    if (strcmp(cmd, "show") == 0)
        return ws_show(argv[go.index]);
    if (strcmp(cmd, "delete") == 0)
        return ws_delete(argv[go.index]);
    return ws_usage();
}
