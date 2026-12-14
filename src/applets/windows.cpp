/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * windows.cpp - The "windows" applet. Shows the top-level windows, with
 * their class, process, state, position and size.
 *
 * The functions are the same as those of WinLister.
 *
 * Usage: windows [-a] [-k] [-c] [text]
 *   -a    Also show the hidden windows.
 *   -k    Also show the child windows (one level).
 *   -c    Write CSV.
 *   text  Show only the windows whose title, class or process name
 *         contains this text.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbproc.h"
#include "../lib/nbutil.h"

/* The options and the state of the applet. */
struct wl_state {
    BOOL all;               /* -a */
    BOOL children;          /* -k */
    BOOL csv;               /* -c */
    const char *text;       /* The filter text, or "". */
    struct nb_proclist pl;  /* The processes, for the process names. */
    DWORD count;            /* The number of windows shown. */
};

/*
 * Writes the name of the process pid into buf (size bytes), or "?" if
 * the snapshot does not contain the process.
 */
static void wl_process_name(const struct wl_state *st, DWORD pid, char *buf, size_t size)
{
    DWORD i;

    for (i = 0; i < st->pl.count; i++) {
        if (st->pl.procs[i].pid == pid) {
            nb_proc_display_name(&st->pl.procs[i], buf, size);
            return;
        }
    }
    lstrcpynA(buf, "?", (int)size);
}

/*
 * Writes one row for the window w. depth is 0 for a top-level window
 * and 1 for a child window.
 */
static void wl_show(struct wl_state *st, HWND w, int depth)
{
    char title[256], cls[128], proc[MAX_PATH], handle[32], pid_text[16], pos[48], size[48];
    const char *state;
    DWORD pid = 0;
    RECT r;

    title[0] = '\0';
    cls[0] = '\0';
    GetWindowTextA(w, title, sizeof title);
    GetClassNameA(w, cls, sizeof cls);
    GetWindowThreadProcessId(w, &pid);
    wl_process_name(st, pid, proc, sizeof proc);
    if (*st->text != '\0' && !nb_contains(title, st->text) && !nb_contains(cls, st->text) &&
        !nb_contains(proc, st->text))
        return;

    if (!IsWindowVisible(w))
        state = "Hidden";
    else if (IsIconic(w))
        state = "Minimized";
    else if (IsZoomed(w))
        state = "Maximized";
    else
        state = "Normal";
    if (!GetWindowRect(w, &r))
        memset(&r, 0, sizeof r);
    sprintf(handle, "0x%08lX", (unsigned long)(ULONG_PTR)w);
    sprintf(pid_text, "%lu", (unsigned long)pid);
    sprintf(pos, "%ld, %ld", (long)r.left, (long)r.top);
    sprintf(size, "%ld x %ld", (long)(r.right - r.left), (long)(r.bottom - r.top));
    st->count++;

    if (st->csv) {
        nb_csv_field(handle, FALSE);
        nb_csv_field(depth > 0 ? "Child" : "Top", FALSE);
        nb_csv_field(title, FALSE);
        nb_csv_field(cls, FALSE);
        nb_csv_field(pid_text, FALSE);
        nb_csv_field(proc, FALSE);
        nb_csv_field(state, FALSE);
        nb_csv_field(pos, FALSE);
        nb_csv_field(size, TRUE);
        return;
    }
    printf("%s%-10s %-9s %6s %-20.20s %-24.24s %s\n", depth > 0 ? "  " : "", handle, state,
           pid_text, proc, cls, title);
}

/*
 * EnumChildWindows callback: shows each direct child window.
 */
static BOOL CALLBACK wl_child(HWND w, LPARAM param)
{
    struct wl_state *st = (struct wl_state *)param;
    HWND parent = GetParent(w);

    /* EnumChildWindows also gives the children of the children. */
    if (parent != NULL && GetParent(parent) != NULL &&
        (GetWindowLongA(parent, GWL_STYLE) & WS_CHILD))
        return TRUE;
    if (st->all || IsWindowVisible(w))
        wl_show(st, w, 1);
    return TRUE;
}

/*
 * EnumWindows callback: shows each top-level window, and its child
 * windows with -k.
 */
static BOOL CALLBACK wl_top(HWND w, LPARAM param)
{
    struct wl_state *st = (struct wl_state *)param;

    if (!st->all && !IsWindowVisible(w))
        return TRUE;
    wl_show(st, w, 0);
    if (st->children)
        EnumChildWindows(w, wl_child, param);
    return TRUE;
}

/*
 * Writes the usage text to standard error.
 */
static void wl_usage(void)
{
    fprintf(stderr, "Usage: windows [-a] [-k] [-c] [text]\n"
                    "  -a    Also show the hidden windows.\n"
                    "  -k    Also show the child windows.\n"
                    "  -c    Write CSV.\n"
                    "  text  Show only the windows that contain this text.\n");
}

/*
 * Entry function of the "windows" applet.
 */
int nb_applet_windows(int argc, char **argv)
{
    static struct wl_state st;
    struct nb_getopt go;
    BOOL bad = FALSE;
    int c;

    memset(&st, 0, sizeof st);
    st.text = "";
    memset(&go, 0, sizeof go);
    while ((c = nb_getopt(argc, argv, "akc", &go)) != -1) {
        if (c == 'a')
            st.all = TRUE;
        else if (c == 'k')
            st.children = TRUE;
        else if (c == 'c')
            st.csv = TRUE;
        else
            bad = TRUE;
    }
    if (bad || argc - go.index > 1) {
        wl_usage();
        return 2;
    }
    if (go.index < argc)
        st.text = argv[go.index];

    /* Without a snapshot, the process names show as "?". */
    if (nb_proc_snapshot(&st.pl, FALSE) != 0)
        memset(&st.pl, 0, sizeof st.pl);
    if (st.csv)
        printf("\"Handle\",\"Level\",\"Title\",\"Class\",\"PID\",\"Process\",\"State\","
               "\"Position\",\"Size\"\n");
    else
        printf("%-10s %-9s %6s %-20s %-24s %s\n", "Handle", "State", "PID", "Process", "Class",
               "Title");
    EnumWindows(wl_top, (LPARAM)&st);
    nb_proc_free(&st.pl);
    if (!st.csv)
        printf("\n%lu windows\n", (unsigned long)st.count);
    return 0;
}
