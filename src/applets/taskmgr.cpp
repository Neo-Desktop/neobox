/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * taskmgr.cpp - The "taskmgr" applet. A task manager with the layout of
 * the Windows 11 Task Manager, for Windows 95 to Windows 11.
 *
 * Usage: taskmgr [-page name] [-resource n] [-selftest seconds]
 *   -page      Open this page: processes, performance, apphistory,
 *              startup, users, details or services.
 *   -resource  Select this card on the Performance page: 0 is the CPU,
 *              1 is memory, then the disks and the network adapters.
 *   -selftest  Show each page in turn, then close after the given
 *              number of seconds. For automatic tests.
 *
 * Layout:
 *   - A navigation pane at the left. The button at the top makes it
 *     wide or narrow.
 *   - A command bar at the top of the content: the page title, a search
 *     box and the page commands (for example "End task").
 *   - The page content: a list view, or the graphs of the Performance
 *     page.
 *
 * The applet uses only USER32, GDI32 and COMCTL32 functions that
 * Windows 95 has. It gets newer functions (DPI, dark title bar) at run
 * time. It follows the light or dark app mode of Windows 10 and later.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>
#include <commctrl.h>
#include <shellapi.h>

#include "../applet.h"
#include "../lib/nbproc.h"
#include "../lib/nbsec.h"
#include "../lib/nbutil.h"
#include "taskmgr/apphist.h"
#include "taskmgr/efficiency.h"
#include "taskmgr/perfdata.h"
#include "taskmgr/procicon.h"
#include "taskmgr_icons.h"

/* ---------------------------------------------------------------- */
/* Constants and types                                              */
/* ---------------------------------------------------------------- */

#define TM_CLASS "NeoboxTaskManager"
#define TM_NAV_CLASS "NeoboxTaskManagerNav"
#define TM_PERF_CLASS "NeoboxTaskManagerPerf"
#define TM_RUN_CLASS "NeoboxTaskManagerRun"

#define TM_MAXCOL 8      /* Most columns of a page. */
#define TM_IMAGENONE (-2) /* I_IMAGENONE: no image in a list view item. */
#define TM_TEXT 96       /* Size of one cell text. */
#define TM_TIMER 1       /* Refresh timer. */
#define TM_TEST_TIMER 2  /* Self-test timer. */

/* Control IDs. */
#define TM_ID_LIST 100
#define TM_ID_SEARCH 101
#define TM_ID_BTN1 102
#define TM_ID_BTN2 103
#define TM_ID_BTN3 104

/* Menu command IDs. */
#define TM_CMD_END 200
#define TM_CMD_END_TREE 201
#define TM_CMD_ECO 202
#define TM_CMD_PRI_BASE 210 /* + index in tm_priorities */

/* The pages, in navigation order. */
enum tm_page {
    TM_PROCESSES,
    TM_PERFORMANCE,
    TM_APPHISTORY,
    TM_STARTUP,
    TM_USERS,
    TM_DETAILS,
    TM_SERVICES,
    TM_PAGE_COUNT
};

/* One column of a list page. */
struct tm_col {
    const char *title; /* Header text. */
    int width;         /* Width at 96 DPI. */
    BOOL numeric;      /* Sort by number and align at the right. */
};

/* One row of a list page. */
struct tm_row {
    char key[TM_TEXT];               /* Identity: PID or name. */
    DWORD pid;                       /* Process ID, or 0. */
    BOOL header;                     /* Group header row, for example "Apps (3)". */
    int image;                       /* Icon index in the process image list, or -1. */
    char text[TM_MAXCOL][TM_TEXT];   /* Cell texts. */
    double num[TM_MAXCOL];           /* Cell numbers for sorting. */
};

/* Data of one page. */
struct tm_page_def {
    const char *name;     /* Name for -page and the title. */
    const char *title;    /* Title in the command bar. */
    int icon;             /* Index in tm_icons (taskmgr_icons.h). */
    int ncols;            /* Number of columns; 0 for no list. */
    struct tm_col cols[TM_MAXCOL];
    const char *buttons[3]; /* Command bar buttons, or NULL. */
};

static const struct tm_page_def tm_pages[TM_PAGE_COUNT] = {
    {"processes", "Processes", 1, 5,
     {{"Name", 260, FALSE}, {"PID", 70, TRUE}, {"Status", 110, FALSE},
      {"CPU", 70, TRUE}, {"Memory", 100, TRUE}},
     {"Run new task", "End task", "Efficiency mode"}},
    {"performance", "Performance", 2, 0, {{NULL, 0, FALSE}},
     {"Run new task", NULL, NULL}},
    {"apphistory", "App history", 7, 5,
     {{"Name", 260, FALSE}, {"CPU time", 110, TRUE}, {"I/O read", 110, TRUE},
      {"I/O write", 110, TRUE}, {"Running", 80, TRUE}},
     {"Run new task", NULL, NULL}},
    {"startup", "Startup apps", 3, 4,
     {{"Name", 220, FALSE}, {"Command", 320, FALSE}, {"Location", 150, FALSE},
      {"Status", 90, FALSE}},
     {"Run new task", NULL, NULL}},
    {"users", "Users", 4, 3,
     {{"User", 260, FALSE}, {"SID", 320, FALSE}, {"Status", 100, FALSE}},
     {"Run new task", NULL, NULL}},
    {"details", "Details", 5, 8,
     {{"Name", 200, FALSE}, {"PID", 60, TRUE}, {"Status", 90, FALSE},
      {"CPU", 55, TRUE}, {"Memory (private)", 120, TRUE}, {"Threads", 65, TRUE},
      {"Handles", 65, TRUE}, {"Priority", 100, FALSE}},
     {"Run new task", "End task", NULL}},
    {"services", "Services", 6, 4,
     {{"Name", 200, FALSE}, {"PID", 60, TRUE}, {"Description", 300, FALSE},
      {"Status", 100, FALSE}},
     {"Start", "Stop", "Restart"}},
};

/* Colors of the theme. */
struct tm_theme {
    COLORREF bg;       /* Window and navigation background. */
    COLORREF content;  /* Content background. */
    COLORREF text;     /* Normal text. */
    COLORREF subtle;   /* Secondary text and grid lines. */
    COLORREF hover;    /* Background of the selected navigation item. */
    COLORREF accent;   /* Accent color. */
    COLORREF fill;     /* Graph fill. */
    COLORREF button;   /* Button background. */
};

/* Previous CPU time of one process, for CPU percentages. */
struct tm_prev {
    DWORD pid;
    ULONGLONG create;
    ULONGLONG cpu;
};

/* Priority classes for the "Set priority" menu. */
static const struct {
    const char *name;
    DWORD cls;
    LONG base;
} tm_priorities[] = {
    {"Realtime", REALTIME_PRIORITY_CLASS, 24},
    {"High", HIGH_PRIORITY_CLASS, 13},
    {"Above normal", 0x00008000 /* ABOVE_NORMAL_PRIORITY_CLASS */, 10},
    {"Normal", NORMAL_PRIORITY_CLASS, 8},
    {"Below normal", 0x00004000 /* BELOW_NORMAL_PRIORITY_CLASS */, 6},
    {"Low", IDLE_PRIORITY_CLASS, 4},
};

/* ---------------------------------------------------------------- */
/* State                                                            */
/* ---------------------------------------------------------------- */

static HINSTANCE tm_inst;
static HWND tm_main, tm_nav, tm_list, tm_perf, tm_search;
static HWND tm_btn[3];
static HIMAGELIST tm_il_spacer; /* Empty images: they set the row height. */
static HIMAGELIST tm_il_procs;  /* Process icons. */
static HFONT tm_font, tm_font_bold, tm_font_title, tm_font_big;
static struct tm_theme tm_col_theme;
static HBRUSH tm_brush_bg, tm_brush_content;
static int tm_dpi = 96;
static enum tm_page tm_cur = TM_PROCESSES;
static BOOL tm_nav_wide = TRUE;

static struct tm_row *tm_rows;
static int tm_nrows;
static int tm_sort_col = -1; /* -1: default order (groups on Processes). */
static BOOL tm_sort_desc;
static char tm_sel_key[TM_TEXT];
static char tm_filter[128];

/* Process data of the last refresh. */
static struct nb_proclist tm_procs;
static struct tm_prev *tm_prev;
static DWORD tm_nprev;
static ULONGLONG tm_prev_time;
static double *tm_cpu_pct; /* CPU percent for each entry of tm_procs. */
static ULONGLONG tm_prev_idle;

/* Performance history. */
static double tm_cpu_hist[TM_HISTORY];
static double tm_mem_hist[TM_HISTORY];
static double tm_cpu_now;
static ULONGLONG tm_mem_total, tm_mem_used, tm_commit_total, tm_commit_used;
static int tm_perf_sel; /* 0 = CPU, 1 = Memory, 2 and more: tm_res */
static struct tm_res tm_res[TM_MAXRES]; /* Disks and network adapters. */
static int tm_nres;
static BOOL tm_9x_cpu_started;
static BOOL tm_hist_started;

/* Self test. */
static unsigned long tm_test_secs;
static unsigned long tm_test_ticks;
static BOOL tm_test_failed; /* A self-test check failed: exit code 3. */

/* ---------------------------------------------------------------- */
/* Helpers                                                          */
/* ---------------------------------------------------------------- */

/*
 * Scales a size at 96 DPI to the DPI of the screen.
 */
static int tm_px(int v)
{
    return MulDiv(v, tm_dpi, 96);
}

/*
 * Makes a font. Tries each face name in the list until Windows has one.
 * points is the height in points; weight is FW_NORMAL, FW_SEMIBOLD or FW_BOLD.
 */
static HFONT tm_make_font(const char *const *faces, int points, int weight)
{
    HDC dc = GetDC(NULL);
    HFONT f = NULL;
    int i;

    for (i = 0; faces[i] != NULL && f == NULL; i++) {
        LOGFONTA lf;
        char face[LF_FACESIZE];
        HFONT old;
        memset(&lf, 0, sizeof lf);
        lf.lfHeight = -MulDiv(points, tm_dpi, 72);
        lf.lfWeight = weight;
        lf.lfCharSet = DEFAULT_CHARSET;
        lf.lfQuality = DEFAULT_QUALITY;
        lstrcpynA(lf.lfFaceName, faces[i], LF_FACESIZE);
        f = CreateFontIndirectA(&lf);
        /* Keep the font only if Windows did not use another face. */
        old = (HFONT)SelectObject(dc, f);
        GetTextFaceA(dc, sizeof face, face);
        SelectObject(dc, old);
        if (_stricmp(face, faces[i]) != 0 && faces[i + 1] != NULL) {
            DeleteObject(f);
            f = NULL;
        }
    }
    ReleaseDC(NULL, dc);
    return f;
}

/*
 * Reads the theme: dark or light app mode, and the accent color.
 */
static void tm_load_theme(void)
{
    DWORD light = 1, accent = 0;
    BOOL dark;

    nb_reg_dword(HKEY_CURRENT_USER,
                 "Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                 "AppsUseLightTheme", &light, 0);
    dark = light == 0;
    if (dark) {
        tm_col_theme.bg = RGB(32, 32, 32);
        tm_col_theme.content = RGB(39, 39, 39);
        tm_col_theme.text = RGB(255, 255, 255);
        tm_col_theme.subtle = RGB(160, 160, 160);
        tm_col_theme.hover = RGB(55, 55, 55);
        tm_col_theme.button = RGB(55, 55, 55);
    } else {
        tm_col_theme.bg = RGB(243, 243, 243);
        tm_col_theme.content = RGB(251, 251, 251);
        tm_col_theme.text = RGB(0, 0, 0);
        tm_col_theme.subtle = RGB(110, 110, 110);
        tm_col_theme.hover = RGB(229, 229, 229);
        tm_col_theme.button = RGB(255, 255, 255);
    }
    /* AccentColor is ABGR, which has the same byte order as COLORREF. */
    if (nb_reg_dword(HKEY_CURRENT_USER, "Software\\Microsoft\\Windows\\DWM", "AccentColor",
                     &accent, 0))
        tm_col_theme.accent = accent & 0x00FFFFFF;
    else
        tm_col_theme.accent = dark ? RGB(96, 205, 255) : RGB(0, 103, 192);
    tm_col_theme.fill = RGB((GetRValue(tm_col_theme.accent) + GetRValue(tm_col_theme.content) * 3) / 4,
                            (GetGValue(tm_col_theme.accent) + GetGValue(tm_col_theme.content) * 3) / 4,
                            (GetBValue(tm_col_theme.accent) + GetBValue(tm_col_theme.content) * 3) / 4);
}

/*
 * Makes the title bar dark in dark mode on Windows 10 and 11.
 */
static void tm_dark_title(HWND hwnd)
{
    typedef LONG(WINAPI * dwm_set_fn)(HWND, DWORD, LPCVOID, DWORD);
    dwm_set_fn set = (dwm_set_fn)(void *)nb_proc("dwmapi.dll", "DwmSetWindowAttribute");
    BOOL on = GetRValue(tm_col_theme.bg) < 128;

    if (set != NULL && on) {
        /* DWMWA_USE_IMMERSIVE_DARK_MODE: 20, older builds used 19. */
        if (set(hwnd, 20, &on, sizeof on) != 0)
            set(hwnd, 19, &on, sizeof on);
    }
}

/*
 * Fills a rectangle with one color.
 */
static void tm_fill(HDC dc, const RECT *r, COLORREF c)
{
    HBRUSH b = CreateSolidBrush(c);
    FillRect(dc, r, b);
    DeleteObject(b);
}

/*
 * Draws a rounded rectangle with a fill color and a border color.
 */
static void tm_round_rect(HDC dc, const RECT *r, int radius, COLORREF fill, COLORREF border)
{
    HBRUSH b = CreateSolidBrush(fill);
    HPEN p = CreatePen(PS_SOLID, 1, border);
    HGDIOBJ ob = SelectObject(dc, b);
    HGDIOBJ op = SelectObject(dc, p);

    RoundRect(dc, r->left, r->top, r->right, r->bottom, radius, radius);
    SelectObject(dc, ob);
    SelectObject(dc, op);
    DeleteObject(b);
    DeleteObject(p);
}

/*
 * Writes a size in bytes as "123.4 MB" or "1.2 GB" into buf.
 */
static void tm_bytes(ULONGLONG v, char *buf)
{
    if (v >= 1024ULL * 1024ULL * 1024ULL)
        sprintf(buf, "%lu.%lu GB", (unsigned long)(v >> 30),
                (unsigned long)(((v >> 20) & 1023ULL) * 10ULL / 1024ULL));
    else
        sprintf(buf, "%lu.%lu MB", (unsigned long)(v >> 20),
                (unsigned long)(((v >> 10) & 1023ULL) * 10ULL / 1024ULL));
}

/*
 * Writes a percentage with one decimal, for example "12.5%", into buf.
 */
static void tm_pct(double v, char *buf)
{
    unsigned long t = (unsigned long)(v * 10.0 + 0.5);
    sprintf(buf, "%lu.%lu%%", t / 10UL, t % 10UL);
}

/*
 * Returns TRUE if the text contains the search filter, ignoring case.
 */
static BOOL tm_match_filter(const char *text)
{
    size_t n = strlen(tm_filter);
    const char *p;

    if (n == 0)
        return TRUE;
    for (p = text; *p != '\0'; p++)
        if (_strnicmp(p, tm_filter, n) == 0)
            return TRUE;
    return FALSE;
}

/*
 * Adds an empty row to the page data. Returns NULL if there is not
 * sufficient memory.
 */
static struct tm_row *tm_add_row(void)
{
    struct tm_row *r = (struct tm_row *)nb_realloc(tm_rows,
                                                   (size_t)(tm_nrows + 1) * sizeof *tm_rows);
    if (r == NULL)
        return NULL;
    tm_rows = r;
    memset(&tm_rows[tm_nrows], 0, sizeof *tm_rows);
    tm_rows[tm_nrows].image = -1;
    return &tm_rows[tm_nrows++];
}

/* ---------------------------------------------------------------- */
/* Data collection                                                  */
/* ---------------------------------------------------------------- */

/*
 * Reads the CPU usage on Windows 9x from HKEY_DYN_DATA. The first call
 * starts the statistic. Returns the percentage, or -1.
 */
static double tm_cpu_9x(void)
{
    HKEY key;
    DWORD v = 0, len = sizeof v, type;

    if (!tm_9x_cpu_started) {
        tm_9x_cpu_started = TRUE;
        if (RegOpenKeyExA(HKEY_DYN_DATA, "PerfStats\\StartStat", 0, KEY_READ, &key) ==
            ERROR_SUCCESS) {
            RegQueryValueExA(key, "KERNEL\\CPUUsage", NULL, &type, (BYTE *)&v, &len);
            RegCloseKey(key);
        }
    }
    if (RegOpenKeyExA(HKEY_DYN_DATA, "PerfStats\\StatData", 0, KEY_READ, &key) !=
        ERROR_SUCCESS)
        return -1.0;
    len = sizeof v;
    if (RegQueryValueExA(key, "KERNEL\\CPUUsage", NULL, &type, (BYTE *)&v, &len) !=
        ERROR_SUCCESS)
        v = 0;
    RegCloseKey(key);
    return v > 100 ? 100.0 : (double)v;
}

/*
 * Takes a new process snapshot. Computes the CPU percentage of each
 * process and of the whole computer from the change since the last
 * snapshot, and updates the performance history.
 */
static void tm_collect(void)
{
    struct nb_proclist pl;
    ULONGLONG now = nb_now();
    ULONGLONG wall = now - tm_prev_time;
    SYSTEM_INFO si;
    DWORD i, j;
    struct tm_prev *np;
    double ncpu;

    GetSystemInfo(&si);
    ncpu = si.dwNumberOfProcessors > 0 ? (double)si.dwNumberOfProcessors : 1.0;
    if (nb_proc_snapshot(&pl, TRUE) != 0)
        return;

    nb_free(tm_cpu_pct);
    tm_cpu_pct = (double *)nb_alloc(pl.count * sizeof(double) + 1);
    np = (struct tm_prev *)nb_alloc(pl.count * sizeof *np + 1);

    tm_cpu_now = 0.0;
    for (i = 0; i < pl.count; i++) {
        const struct nb_proc *p = &pl.procs[i];
        ULONGLONG cpu = p->kernel + p->user;
        if (np != NULL) {
            np[i].pid = p->pid;
            np[i].create = p->create;
            np[i].cpu = cpu;
        }
        if (!pl.detailed || tm_cpu_pct == NULL || tm_prev_time == 0 || wall == 0)
            continue;
        for (j = 0; j < tm_nprev; j++) {
            if (tm_prev[j].pid == p->pid && tm_prev[j].create == p->create) {
                ULONGLONG d = cpu >= tm_prev[j].cpu ? cpu - tm_prev[j].cpu : 0;
                double pct = (double)d * 100.0 / ((double)wall * ncpu);
                tm_cpu_pct[i] = pct > 100.0 ? 100.0 : pct;
                break;
            }
        }
    }
    if (pl.detailed) {
        /* The CPU usage is all time that is not in the Idle process. */
        for (i = 0; i < pl.count; i++) {
            if (pl.procs[i].pid == 0) {
                ULONGLONG idle = pl.procs[i].kernel + pl.procs[i].user;
                if (tm_prev_time != 0 && wall != 0 && idle >= tm_prev_idle) {
                    double pct = 100.0 - (double)(idle - tm_prev_idle) * 100.0 /
                                             ((double)wall * ncpu);
                    tm_cpu_now = pct < 0.0 ? 0.0 : pct > 100.0 ? 100.0 : pct;
                }
                tm_prev_idle = idle;
                break;
            }
        }
    } else {
        double v = tm_cpu_9x();
        tm_cpu_now = v < 0.0 ? 0.0 : v;
    }

    nb_free(tm_prev);
    tm_prev = np;
    tm_nprev = np != NULL ? pl.count : 0;
    tm_prev_time = now;
    nb_proc_free(&tm_procs);
    tm_procs = pl;
    tm_hist_update(&tm_procs);

    /* Memory. */
    {
        typedef BOOL(WINAPI * memex_fn)(void *);
        struct {
            DWORD length, load;
            ULONGLONG total_phys, avail_phys, total_page, avail_page, total_virt, avail_virt,
                avail_ext;
        } mx;
        memex_fn memex = (memex_fn)(void *)nb_proc("kernel32.dll", "GlobalMemoryStatusEx");
        memset(&mx, 0, sizeof mx);
        mx.length = sizeof mx;
        if (memex != NULL && memex(&mx)) {
            tm_mem_total = mx.total_phys;
            tm_mem_used = mx.total_phys - mx.avail_phys;
            tm_commit_total = mx.total_page;
            tm_commit_used = mx.total_page - mx.avail_page;
        } else {
            MEMORYSTATUS ms;
            memset(&ms, 0, sizeof ms);
            ms.dwLength = sizeof ms;
            GlobalMemoryStatus(&ms);
            tm_mem_total = ms.dwTotalPhys;
            tm_mem_used = ms.dwTotalPhys - ms.dwAvailPhys;
            tm_commit_total = ms.dwTotalPageFile;
            tm_commit_used = ms.dwTotalPageFile - ms.dwAvailPageFile;
        }
    }

    if (!tm_hist_started) {
        /* Start the graphs at the first values, not at zero. */
        int k;
        double mem = tm_mem_total ? (double)tm_mem_used * 100.0 / (double)tm_mem_total : 0.0;
        for (k = 0; k < TM_HISTORY; k++) {
            tm_cpu_hist[k] = tm_cpu_now;
            tm_mem_hist[k] = mem;
        }
        tm_hist_started = TRUE;
    }
    memmove(tm_cpu_hist, tm_cpu_hist + 1, (TM_HISTORY - 1) * sizeof(double));
    memmove(tm_mem_hist, tm_mem_hist + 1, (TM_HISTORY - 1) * sizeof(double));
    tm_cpu_hist[TM_HISTORY - 1] = tm_cpu_now;
    tm_mem_hist[TM_HISTORY - 1] =
        tm_mem_total ? (double)tm_mem_used * 100.0 / (double)tm_mem_total : 0.0;
    tm_res_update(tm_res, tm_nres);
}

/* State of tm_enum_windows: the PIDs that own a visible top window. */
struct tm_apps {
    DWORD *pids;
    DWORD count;
    DWORD cap;
};

/*
 * EnumWindows callback. Adds the process of a visible, unowned top
 * window with a title to the list of apps.
 */
static BOOL CALLBACK tm_enum_windows(HWND hwnd, LPARAM lp)
{
    struct tm_apps *a = (struct tm_apps *)lp;
    DWORD pid = 0;
    char title[8];

    if (!IsWindowVisible(hwnd) || GetWindow(hwnd, GW_OWNER) != NULL ||
        GetWindowTextA(hwnd, title, sizeof title) == 0)
        return TRUE;
    GetWindowThreadProcessId(hwnd, &pid);
    if (a->count == a->cap) {
        DWORD *n = (DWORD *)nb_realloc(a->pids, (a->cap + 32) * sizeof(DWORD));
        if (n == NULL)
            return FALSE;
        a->pids = n;
        a->cap += 32;
    }
    a->pids[a->count++] = pid;
    return TRUE;
}

/*
 * Returns TRUE if all threads of a process wait with the reason
 * "Suspended".
 */
static BOOL tm_is_suspended(const struct nb_proc *p)
{
    DWORD i;

    if (p->thread_count == 0 || p->pid == 0)
        return FALSE;
    for (i = 0; i < p->thread_count; i++)
        if (p->threads[i].state != 5 || p->threads[i].wait_reason != 5)
            return FALSE;
    return TRUE;
}

/*
 * Returns the name of a base priority, for example "Normal".
 */
static const char *tm_priority_name(LONG base)
{
    size_t i;

    for (i = 0; i < sizeof tm_priorities / sizeof tm_priorities[0]; i++)
        if (base >= tm_priorities[i].base)
            return tm_priorities[i].name;
    return "Low";
}

/*
 * Returns the priority class name of a process. Asks Windows for the
 * priority class; if it cannot, uses the base priority of the snapshot.
 */
static const char *tm_process_priority(const struct nb_proc *p)
{
    HANDLE h = OpenProcess(PROCESS_QUERY_INFORMATION, FALSE, p->pid);
    size_t i;

    if (h != NULL) {
        DWORD cls = GetPriorityClass(h);
        CloseHandle(h);
        for (i = 0; cls != 0 && i < sizeof tm_priorities / sizeof tm_priorities[0]; i++)
            if (tm_priorities[i].cls == cls)
                return tm_priorities[i].name;
    }
    return tm_priority_name(p->pri);
}

/*
 * Fills the rows of the Processes page (details FALSE) or the Details
 * page (details TRUE) from the last snapshot.
 */
static void tm_rows_processes(BOOL details)
{
    struct tm_apps apps;
    DWORD i, j;

    memset(&apps, 0, sizeof apps);
    if (!details)
        EnumWindows(tm_enum_windows, (LPARAM)&apps);

    for (i = 0; i < tm_procs.count; i++) {
        const struct nb_proc *p = &tm_procs.procs[i];
        struct tm_row *r;
        char name[MAX_PATH];
        double cpu = tm_cpu_pct != NULL ? tm_cpu_pct[i] : 0.0;
        BOOL app = FALSE;

        nb_proc_display_name(p, name, sizeof name);
        if (details)
            lstrcpynA(name, p->name[0] ? p->name : name, sizeof name);
        else if (p->pid == GetCurrentProcessId())
            lstrcpyA(name, "Task Manager");
        if (!tm_match_filter(name))
            continue;
        for (j = 0; j < apps.count; j++)
            if (apps.pids[j] == p->pid)
                app = TRUE;
        r = tm_add_row();
        if (r == NULL)
            break;
        sprintf(r->key, "%lu", (unsigned long)p->pid);
        r->pid = p->pid;
        r->image = tm_icons_get(p->pid, p->create);
        lstrcpynA(r->text[0], name, TM_TEXT);
        sprintf(r->text[1], "%lu", (unsigned long)p->pid);
        r->num[1] = (double)p->pid;
        lstrcpyA(r->text[2], tm_is_suspended(p)                  ? "Suspended"
                             : tm_eco_get(p->pid, p->create) ? "Efficiency mode"
                             : details                       ? "Running"
                                                             : "");
        if (tm_procs.detailed) {
            tm_pct(cpu, r->text[3]);
            r->num[3] = cpu;
            tm_bytes(details ? p->priv : p->ws, r->text[4]);
            r->num[4] = (double)(details ? p->priv : p->ws);
        } else {
            lstrcpyA(r->text[3], "-");
            lstrcpyA(r->text[4], "-");
        }
        /* Column 7 of the Processes page is not shown; it keeps the group. */
        r->num[7] = app ? 1.0 : 0.0;
        if (details) {
            sprintf(r->text[5], "%lu", (unsigned long)p->nthreads);
            r->num[5] = (double)p->nthreads;
            if (tm_procs.detailed) {
                sprintf(r->text[6], "%lu", (unsigned long)p->handles);
                r->num[6] = (double)p->handles;
            } else {
                lstrcpyA(r->text[6], "-");
            }
            lstrcpyA(r->text[7], tm_process_priority(p));
            r->num[7] = (double)p->pri;
        }
    }
    nb_free(apps.pids);
}

/*
 * Fills the rows of the App history page: one row for each program,
 * with the most CPU time first.
 */
static void tm_rows_apphistory(void)
{
    const struct tm_app_usage *apps;
    int n = tm_hist_list(&apps), i;

    for (i = 0; i < n; i++) {
        const struct tm_app_usage *a = &apps[i];
        struct tm_row *r;
        ULONGLONG s = a->cpu / 10000000ULL;
        if (!tm_match_filter(a->name))
            continue;
        r = tm_add_row();
        if (r == NULL)
            break;
        lstrcpynA(r->key, a->name, TM_TEXT);
        lstrcpynA(r->text[0], a->name, TM_TEXT);
        sprintf(r->text[1], "%lu:%02lu:%02lu", (unsigned long)(s / 3600ULL),
                (unsigned long)((s / 60ULL) % 60ULL), (unsigned long)(s % 60ULL));
        r->num[1] = (double)a->cpu;
        tm_bytes(a->read, r->text[2]);
        r->num[2] = (double)a->read;
        tm_bytes(a->write, r->text[3]);
        r->num[3] = (double)a->write;
        sprintf(r->text[4], "%lu", (unsigned long)a->running);
        r->num[4] = (double)a->running;
    }
    /* The default order: the most CPU time first. */
    if (tm_sort_col < 0) {
        int j;
        for (i = 1; i < tm_nrows; i++) {
            struct tm_row t = tm_rows[i];
            for (j = i - 1; j >= 0 && tm_rows[j].num[1] < t.num[1]; j--)
                tm_rows[j + 1] = tm_rows[j];
            tm_rows[j + 1] = t;
        }
    }
}

/*
 * Adds the programs of one Run key to the Startup page.
 */
static void tm_rows_run_key(HKEY root, const char *path, const char *location,
                            const char *approved)
{
    HKEY key;
    char name[256], cmd[1024];
    DWORD i, nlen, clen, type;

    if (RegOpenKeyExA(root, path, 0, KEY_READ, &key) != ERROR_SUCCESS)
        return;
    for (i = 0;; i++) {
        struct tm_row *r;
        BYTE state[12];
        DWORD slen = sizeof state;
        HKEY ak;
        nlen = sizeof name;
        clen = sizeof cmd;
        if (RegEnumValueA(key, i, name, &nlen, NULL, &type, (BYTE *)cmd, &clen) !=
            ERROR_SUCCESS)
            break;
        if (type != REG_SZ && type != REG_EXPAND_SZ)
            continue;
        cmd[sizeof cmd - 1] = '\0';
        if (!tm_match_filter(name))
            continue;
        r = tm_add_row();
        if (r == NULL)
            break;
        _snprintf(r->key, TM_TEXT, "%s|%s", location, name);
        r->key[TM_TEXT - 1] = '\0';
        lstrcpynA(r->text[0], name[0] ? name : "(default)", TM_TEXT);
        lstrcpynA(r->text[1], cmd, TM_TEXT);
        lstrcpynA(r->text[2], location, TM_TEXT);
        lstrcpyA(r->text[3], "Enabled");
        /* Windows 8 and later keep the disabled state in StartupApproved. */
        if (approved != NULL && RegOpenKeyExA(root, approved, 0, KEY_READ, &ak) == ERROR_SUCCESS) {
            if (RegQueryValueExA(ak, name, NULL, &type, state, &slen) == ERROR_SUCCESS &&
                slen > 0 && (state[0] & 1))
                lstrcpyA(r->text[3], "Disabled");
            RegCloseKey(ak);
        }
    }
    RegCloseKey(key);
}

/*
 * Adds the files of one Startup folder to the Startup page. The
 * registry value "value" of Shell Folders names the folder.
 */
static void tm_rows_startup_folder(HKEY root, const char *value, const char *location)
{
    char dir[MAX_PATH], pattern[MAX_PATH + 4];
    WIN32_FIND_DATAA fd;
    HANDLE h;

    if (!nb_reg_string(root, "Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Shell Folders",
                       value, dir, sizeof dir, 0))
        return;
    _snprintf(pattern, sizeof pattern, "%s\\*", dir);
    pattern[sizeof pattern - 1] = '\0';
    h = FindFirstFileA(pattern, &fd);
    if (h == INVALID_HANDLE_VALUE)
        return;
    do {
        struct tm_row *r;
        if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ||
            _stricmp(fd.cFileName, "desktop.ini") == 0 || !tm_match_filter(fd.cFileName))
            continue;
        r = tm_add_row();
        if (r == NULL)
            break;
        _snprintf(r->key, TM_TEXT, "%s|%s", location, fd.cFileName);
        r->key[TM_TEXT - 1] = '\0';
        lstrcpynA(r->text[0], fd.cFileName, TM_TEXT);
        _snprintf(r->text[1], TM_TEXT, "%s\\%s", dir, fd.cFileName);
        r->text[1][TM_TEXT - 1] = '\0';
        lstrcpynA(r->text[2], location, TM_TEXT);
        lstrcpyA(r->text[3], "Enabled");
    } while (FindNextFileA(h, &fd));
    FindClose(h);
}

/*
 * Fills the rows of the Startup apps page.
 */
static void tm_rows_startup(void)
{
    static const char run[] = "Software\\Microsoft\\Windows\\CurrentVersion\\Run";
    static const char approved[] =
        "Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\StartupApproved\\Run";

    tm_rows_run_key(HKEY_CURRENT_USER, run, "Registry (user)", approved);
    tm_rows_run_key(HKEY_LOCAL_MACHINE, run, "Registry (machine)", approved);
    if (nb_is_win9x())
        tm_rows_run_key(HKEY_LOCAL_MACHINE,
                        "Software\\Microsoft\\Windows\\CurrentVersion\\RunServices",
                        "Registry (services)", NULL);
    tm_rows_startup_folder(HKEY_CURRENT_USER, "Startup", "Startup folder (user)");
    tm_rows_startup_folder(HKEY_LOCAL_MACHINE, "Common Startup", "Startup folder (all)");
}

/*
 * Fills the rows of the Users page. On NT, the users are the loaded
 * profiles below HKEY_USERS. On 9x, the user is the current user.
 */
static void tm_rows_users(void)
{
    char name[256], account[512];
    DWORD i, nlen;

    if (nb_is_win9x()) {
        struct tm_row *r;
        nlen = sizeof name;
        if (!GetUserNameA(name, &nlen))
            lstrcpyA(name, "(no user)");
        r = tm_add_row();
        if (r != NULL) {
            lstrcpynA(r->key, name, TM_TEXT);
            lstrcpynA(r->text[0], name, TM_TEXT);
            lstrcpyA(r->text[2], "Active");
        }
        return;
    }
    for (i = 0;; i++) {
        struct tm_row *r;
        PSID sid;
        nlen = sizeof name;
        if (RegEnumKeyExA(HKEY_USERS, i, name, &nlen, NULL, NULL, NULL, NULL) != ERROR_SUCCESS)
            break;
        if (_strnicmp(name, "S-1-5-21-", 9) != 0 || strchr(name, '_') != NULL)
            continue;
        sid = nb_string_to_sid(name);
        if (sid == NULL || !nb_sid_to_name(NULL, sid, account, sizeof account))
            lstrcpynA(account, name, sizeof account);
        nb_free(sid);
        if (!tm_match_filter(account))
            continue;
        r = tm_add_row();
        if (r == NULL)
            break;
        lstrcpynA(r->key, name, TM_TEXT);
        lstrcpynA(r->text[0], account, TM_TEXT);
        lstrcpynA(r->text[1], name, TM_TEXT);
        lstrcpyA(r->text[2], "Active");
    }
}

/* The service functions, from advapi32.dll at run time. */
typedef SC_HANDLE(WINAPI *tm_open_scm_fn)(LPCSTR, LPCSTR, DWORD);
typedef SC_HANDLE(WINAPI *tm_open_svc_fn)(SC_HANDLE, LPCSTR, DWORD);
typedef BOOL(WINAPI *tm_close_svc_fn)(SC_HANDLE);
typedef BOOL(WINAPI *tm_enum_ex_fn)(SC_HANDLE, int, DWORD, DWORD, LPBYTE, DWORD, LPDWORD,
                                    LPDWORD, LPDWORD, LPCSTR);
typedef BOOL(WINAPI *tm_enum_fn)(SC_HANDLE, DWORD, DWORD, LPENUM_SERVICE_STATUSA, DWORD,
                                 LPDWORD, LPDWORD, LPDWORD);
typedef BOOL(WINAPI *tm_start_svc_fn)(SC_HANDLE, DWORD, LPCSTR *);
typedef BOOL(WINAPI *tm_control_svc_fn)(SC_HANDLE, DWORD, LPSERVICE_STATUS);
typedef BOOL(WINAPI *tm_query_svc_fn)(SC_HANDLE, LPSERVICE_STATUS);

/*
 * Returns the display name of a service state.
 */
static const char *tm_svc_state(DWORD s)
{
    switch (s) {
    case SERVICE_RUNNING: return "Running";
    case SERVICE_STOPPED: return "Stopped";
    case SERVICE_PAUSED: return "Paused";
    case SERVICE_START_PENDING: return "Starting";
    case SERVICE_STOP_PENDING: return "Stopping";
    default: return "Pending";
    }
}

/*
 * Fills the rows of the Services page. Uses EnumServicesStatusExA (2000
 * and later) for the PIDs, else EnumServicesStatusA.
 */
static void tm_rows_services(void)
{
    tm_open_scm_fn open_scm = (tm_open_scm_fn)(void *)nb_proc("advapi32.dll", "OpenSCManagerA");
    tm_close_svc_fn close_svc =
        (tm_close_svc_fn)(void *)nb_proc("advapi32.dll", "CloseServiceHandle");
    tm_enum_ex_fn enum_ex = (tm_enum_ex_fn)(void *)nb_proc("advapi32.dll", "EnumServicesStatusExA");
    tm_enum_fn enum_old = (tm_enum_fn)(void *)nb_proc("advapi32.dll", "EnumServicesStatusA");
    SC_HANDLE scm;
    BYTE *buf;
    DWORD size = 128 * 1024, needed = 0, count = 0, resume = 0, i;
    BOOL ok;

    if (nb_is_win9x() || open_scm == NULL || close_svc == NULL ||
        (enum_ex == NULL && enum_old == NULL)) {
        struct tm_row *r = tm_add_row();
        if (r != NULL) {
            r->header = TRUE;
            lstrcpyA(r->text[0], "This Windows does not have services.");
        }
        return;
    }
    scm = open_scm(NULL, NULL, SC_MANAGER_CONNECT | SC_MANAGER_ENUMERATE_SERVICE);
    if (scm == NULL)
        return;
    buf = (BYTE *)nb_alloc(size);
    if (buf == NULL) {
        close_svc(scm);
        return;
    }
    for (;;) {
        resume = 0;
        if (enum_ex != NULL)
            ok = enum_ex(scm, 0, SERVICE_WIN32, SERVICE_STATE_ALL, buf, size, &needed, &count,
                         &resume, NULL);
        else
            ok = enum_old(scm, SERVICE_WIN32, SERVICE_STATE_ALL, (LPENUM_SERVICE_STATUSA)buf,
                          size, &needed, &count, &resume);
        if (ok || GetLastError() != ERROR_MORE_DATA)
            break;
        {
            BYTE *nbuf = (BYTE *)nb_realloc(buf, size + needed + 4096);
            if (nbuf == NULL)
                break;
            buf = nbuf;
            size += needed + 4096;
        }
    }
    for (i = 0; ok && i < count; i++) {
        const char *name, *display;
        DWORD state, pid = 0;
        struct tm_row *r;
        if (enum_ex != NULL) {
            const ENUM_SERVICE_STATUS_PROCESSA *e = (const ENUM_SERVICE_STATUS_PROCESSA *)buf + i;
            name = e->lpServiceName;
            display = e->lpDisplayName;
            state = e->ServiceStatusProcess.dwCurrentState;
            pid = e->ServiceStatusProcess.dwProcessId;
        } else {
            const ENUM_SERVICE_STATUSA *e = (const ENUM_SERVICE_STATUSA *)buf + i;
            name = e->lpServiceName;
            display = e->lpDisplayName;
            state = e->ServiceStatus.dwCurrentState;
        }
        if (!tm_match_filter(name) && !tm_match_filter(display))
            continue;
        r = tm_add_row();
        if (r == NULL)
            break;
        lstrcpynA(r->key, name, TM_TEXT);
        lstrcpynA(r->text[0], name, TM_TEXT);
        if (pid != 0) {
            sprintf(r->text[1], "%lu", (unsigned long)pid);
            r->num[1] = (double)pid;
        }
        lstrcpynA(r->text[2], display, TM_TEXT);
        lstrcpyA(r->text[3], tm_svc_state(state));
        r->pid = pid;
    }
    nb_free(buf);
    close_svc(scm);
}

/* Page whose rows tm_compare sorts. */
static enum tm_page tm_sort_page;

/*
 * qsort compare function for rows. Uses the current sort column, or
 * the default order of the page.
 */
static int tm_compare(const void *a, const void *b)
{
    const struct tm_row *x = (const struct tm_row *)a;
    const struct tm_row *y = (const struct tm_row *)b;
    int c = tm_sort_col;
    int r;

    if (c < 0) {
        /* Default: on Processes, apps first; then by name. */
        if (tm_sort_page == TM_PROCESSES && x->num[7] != y->num[7])
            return x->num[7] > y->num[7] ? -1 : 1;
        return _stricmp(x->text[0], y->text[0]);
    }
    if (tm_pages[tm_sort_page].cols[c].numeric)
        r = x->num[c] < y->num[c] ? -1 : x->num[c] > y->num[c] ? 1 : 0;
    else
        r = _stricmp(x->text[c], y->text[c]);
    if (r == 0)
        r = _stricmp(x->text[0], y->text[0]);
    return tm_sort_desc ? -r : r;
}

/*
 * Inserts the group header rows "Apps (n)" and "Background processes
 * (n)" into the sorted Processes rows.
 */
static void tm_insert_groups(void)
{
    int apps = 0, i, n = tm_nrows;
    struct tm_row *rows;

    for (i = 0; i < n; i++)
        if (tm_rows[i].num[7] != 0.0)
            apps++;
    rows = (struct tm_row *)nb_alloc((size_t)(n + 2) * sizeof *rows);
    if (rows == NULL)
        return;
    rows[0].header = TRUE;
    sprintf(rows[0].text[0], "Apps (%d)", apps);
    lstrcpyA(rows[0].key, "#apps");
    memcpy(rows + 1, tm_rows, (size_t)apps * sizeof *rows);
    rows[apps + 1].header = TRUE;
    sprintf(rows[apps + 1].text[0], "Background processes (%d)", n - apps);
    lstrcpyA(rows[apps + 1].key, "#background");
    memcpy(rows + apps + 2, tm_rows + apps, (size_t)(n - apps) * sizeof *rows);
    nb_free(tm_rows);
    tm_rows = rows;
    tm_nrows = n + 2;
}

/* ---------------------------------------------------------------- */
/* List view                                                        */
/* ---------------------------------------------------------------- */

/*
 * Makes the list view columns of the current page.
 */
static void tm_list_columns(void)
{
    const struct tm_page_def *pg = &tm_pages[tm_cur];
    LVCOLUMNA col;
    int i;

    ListView_DeleteAllItems(tm_list);
    while (ListView_DeleteColumn(tm_list, 0))
        ;
    for (i = 0; i < pg->ncols; i++) {
        memset(&col, 0, sizeof col);
        col.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_FMT;
        col.fmt = pg->cols[i].numeric ? LVCFMT_RIGHT : LVCFMT_LEFT;
        if (i == 0)
            col.fmt = LVCFMT_LEFT; /* The first column is always at the left. */
        col.cx = tm_px(pg->cols[i].width);
        col.pszText = (char *)pg->cols[i].title;
        SendMessageA(tm_list, LVM_INSERTCOLUMNA, (WPARAM)i, (LPARAM)&col);
    }
}

/*
 * Collects the rows of the current page, sorts them and writes them to
 * the list view. Changes only the cells that changed, so that the list
 * does not flicker and keeps its scroll position.
 */
static void tm_list_refresh(void)
{
    const struct tm_page_def *pg = &tm_pages[tm_cur];
    char old[TM_TEXT];
    LVITEMA it;
    int count, i, c;

    if (pg->ncols == 0)
        return;
    nb_free(tm_rows);
    tm_rows = NULL;
    tm_nrows = 0;
    switch (tm_cur) {
    case TM_PROCESSES: tm_rows_processes(FALSE); break;
    case TM_DETAILS: tm_rows_processes(TRUE); break;
    case TM_APPHISTORY: tm_rows_apphistory(); break;
    case TM_STARTUP: tm_rows_startup(); break;
    case TM_USERS: tm_rows_users(); break;
    case TM_SERVICES: tm_rows_services(); break;
    default: break;
    }
    tm_sort_page = tm_cur;
    if (tm_nrows > 1 && !tm_rows[0].header)
        qsort(tm_rows, (size_t)tm_nrows, sizeof *tm_rows, tm_compare);
    if (tm_cur == TM_PROCESSES && tm_sort_col < 0 && tm_filter[0] == '\0')
        tm_insert_groups();

    SendMessageA(tm_list, WM_SETREDRAW, FALSE, 0);
    count = ListView_GetItemCount(tm_list);
    while (count < tm_nrows) {
        memset(&it, 0, sizeof it);
        it.mask = LVIF_TEXT;
        it.iItem = count;
        it.pszText = (char *)"";
        SendMessageA(tm_list, LVM_INSERTITEMA, 0, (LPARAM)&it);
        count++;
    }
    while (count > tm_nrows)
        ListView_DeleteItem(tm_list, --count);

    for (i = 0; i < tm_nrows; i++) {
        UINT state = (!tm_rows[i].header && strcmp(tm_rows[i].key, tm_sel_key) == 0)
                         ? (LVIS_SELECTED | LVIS_FOCUSED)
                         : 0;
        for (c = 0; c < pg->ncols; c++) {
            memset(&it, 0, sizeof it);
            it.iSubItem = c;
            it.pszText = old;
            it.cchTextMax = sizeof old;
            old[0] = '\0';
            SendMessageA(tm_list, LVM_GETITEMTEXTA, (WPARAM)i, (LPARAM)&it);
            if (strcmp(old, tm_rows[i].text[c]) != 0) {
                it.pszText = tm_rows[i].text[c];
                SendMessageA(tm_list, LVM_SETITEMTEXTA, (WPARAM)i, (LPARAM)&it);
            }
        }
        {
            /* Header rows and pages without icons show no image. */
            int image = tm_rows[i].image >= 0 ? tm_rows[i].image : TM_IMAGENONE;
            memset(&it, 0, sizeof it);
            it.mask = LVIF_IMAGE;
            it.iItem = i;
            SendMessageA(tm_list, LVM_GETITEMA, 0, (LPARAM)&it);
            if (it.iImage != image) {
                it.iImage = image;
                SendMessageA(tm_list, LVM_SETITEMA, 0, (LPARAM)&it);
            }
        }
        if ((ListView_GetItemState(tm_list, i, LVIS_SELECTED) & LVIS_SELECTED) !=
            (state & LVIS_SELECTED))
            ListView_SetItemState(tm_list, i, state, LVIS_SELECTED | LVIS_FOCUSED);
    }
    SendMessageA(tm_list, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(tm_list, NULL, FALSE);
}

/*
 * Returns the selected row, or NULL.
 */
static const struct tm_row *tm_selected(void)
{
    int i = ListView_GetNextItem(tm_list, -1, LVNI_SELECTED);

    if (i < 0 || i >= tm_nrows || tm_rows[i].header)
        return NULL;
    return &tm_rows[i];
}

/* ---------------------------------------------------------------- */
/* Commands                                                         */
/* ---------------------------------------------------------------- */

/*
 * Stops a process and, if tree is TRUE, its child processes.
 */
static void tm_end_process(DWORD pid, BOOL tree, int depth)
{
    HANDLE h;
    DWORD i;

    if (tree && depth < 32) {
        for (i = 0; i < tm_procs.count; i++) {
            const struct nb_proc *c = &tm_procs.procs[i];
            if (c->ppid == pid && c->pid != pid && c->pid != 0)
                tm_end_process(c->pid, TRUE, depth + 1);
        }
    }
    h = OpenProcess(PROCESS_TERMINATE, FALSE, pid);
    if (h == NULL || !TerminateProcess(h, 1)) {
        char msg[128];
        sprintf(msg, "Cannot end process %lu (error %lu).", (unsigned long)pid,
                (unsigned long)GetLastError());
        MessageBoxA(tm_main, msg, "Task Manager", MB_OK | MB_ICONWARNING);
    }
    if (h != NULL)
        CloseHandle(h);
}

/*
 * Sets the priority class of a process.
 */
static void tm_set_priority(DWORD pid, DWORD cls)
{
    HANDLE h = OpenProcess(PROCESS_SET_INFORMATION, FALSE, pid);

    if (h == NULL || !SetPriorityClass(h, cls)) {
        char msg[128];
        sprintf(msg, "Cannot change the priority (error %lu).", (unsigned long)GetLastError());
        MessageBoxA(tm_main, msg, "Task Manager", MB_OK | MB_ICONWARNING);
    }
    if (h != NULL)
        CloseHandle(h);
}

/*
 * Self test of the efficiency mode: turns it on and off for this
 * process. Sets tm_test_failed if a step fails.
 */
static void tm_test_eco(void)
{
    DWORD i, pid = GetCurrentProcessId();
    for (i = 0; i < tm_procs.count; i++) {
        const struct nb_proc *p = &tm_procs.procs[i];
        if (p->pid != pid)
            continue;
        if (!tm_eco_set(pid, p->create, TRUE) || !tm_eco_get(pid, p->create) ||
            GetPriorityClass(GetCurrentProcess()) != IDLE_PRIORITY_CLASS ||
            !tm_eco_set(pid, p->create, FALSE) || tm_eco_get(pid, p->create) ||
            GetPriorityClass(GetCurrentProcess()) != NORMAL_PRIORITY_CLASS)
            tm_test_failed = TRUE;
        return;
    }
    tm_test_failed = TRUE; /* This process is not in the snapshot. */
}

/*
 * Turns the efficiency mode of a process on if it is off, or off if it
 * is on. Shows a message on error.
 */
static void tm_toggle_eco(DWORD pid)
{
    DWORD i;
    for (i = 0; i < tm_procs.count; i++) {
        const struct nb_proc *p = &tm_procs.procs[i];
        if (p->pid != pid)
            continue;
        if (!tm_eco_set(pid, p->create, !tm_eco_get(pid, p->create))) {
            char msg[128];
            sprintf(msg, "Cannot change the efficiency mode (error %lu).",
                    (unsigned long)GetLastError());
            MessageBoxA(tm_main, msg, "Task Manager", MB_OK | MB_ICONWARNING);
        }
        return;
    }
}

/*
 * Starts, stops or restarts the selected service. what is 0 (start),
 * 1 (stop) or 2 (restart).
 */
static void tm_service_command(const char *name, int what)
{
    tm_open_scm_fn open_scm = (tm_open_scm_fn)(void *)nb_proc("advapi32.dll", "OpenSCManagerA");
    tm_open_svc_fn open_svc = (tm_open_svc_fn)(void *)nb_proc("advapi32.dll", "OpenServiceA");
    tm_close_svc_fn close_svc =
        (tm_close_svc_fn)(void *)nb_proc("advapi32.dll", "CloseServiceHandle");
    tm_start_svc_fn start_svc = (tm_start_svc_fn)(void *)nb_proc("advapi32.dll", "StartServiceA");
    tm_control_svc_fn control =
        (tm_control_svc_fn)(void *)nb_proc("advapi32.dll", "ControlService");
    tm_query_svc_fn query = (tm_query_svc_fn)(void *)nb_proc("advapi32.dll", "QueryServiceStatus");
    SC_HANDLE scm, svc;
    SERVICE_STATUS st;
    BOOL ok = TRUE;
    HCURSOR old;

    if (open_scm == NULL || open_svc == NULL || close_svc == NULL || start_svc == NULL ||
        control == NULL || query == NULL)
        return;
    scm = open_scm(NULL, NULL, SC_MANAGER_CONNECT);
    if (scm == NULL)
        return;
    svc = open_svc(scm, name, SERVICE_START | SERVICE_STOP | SERVICE_QUERY_STATUS);
    if (svc == NULL) {
        ok = FALSE;
    } else {
        old = SetCursor(LoadCursor(NULL, IDC_WAIT));
        if (what >= 1) {
            DWORD t = GetTickCount();
            ok = control(svc, SERVICE_CONTROL_STOP, &st) ||
                 GetLastError() == ERROR_SERVICE_NOT_ACTIVE;
            while (ok && query(svc, &st) && st.dwCurrentState != SERVICE_STOPPED &&
                   GetTickCount() - t < 20000)
                Sleep(200);
        }
        if (ok && what != 1)
            ok = start_svc(svc, 0, NULL);
        SetCursor(old);
    }
    if (!ok) {
        char msg[300];
        _snprintf(msg, sizeof msg, "Cannot change the service %s (error %lu).", name,
                  (unsigned long)GetLastError());
        msg[sizeof msg - 1] = '\0';
        MessageBoxA(tm_main, msg, "Task Manager", MB_OK | MB_ICONWARNING);
    }
    if (svc != NULL)
        close_svc(svc);
    close_svc(scm);
}

/* Controls of the "Run new task" window. */
static HWND tm_run_edit;
static BOOL tm_run_done;

/*
 * Window procedure of the "Run new task" window.
 */
static LRESULT CALLBACK tm_run_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_COMMAND:
        if (LOWORD(wp) == IDOK) {
            char cmd[MAX_PATH * 2];
            GetWindowTextA(tm_run_edit, cmd, sizeof cmd);
            if (cmd[0] != '\0' &&
                (UINT_PTR)ShellExecuteA(tm_main, NULL, cmd, NULL, NULL, SW_SHOWNORMAL) <= 32) {
                /* ShellExecute does not accept arguments in the file
                 * name; WinExec does. */
                if (WinExec(cmd, SW_SHOWNORMAL) <= 31) {
                    MessageBoxA(hwnd, "Windows cannot find the program.", "Run new task",
                                MB_OK | MB_ICONWARNING);
                    return 0;
                }
            }
            DestroyWindow(hwnd);
        } else if (LOWORD(wp) == IDCANCEL) {
            DestroyWindow(hwnd);
        }
        return 0;
    case WM_CLOSE:
        DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
        tm_run_done = TRUE;
        return 0;
    case WM_CTLCOLORSTATIC:
        SetBkColor((HDC)wp, tm_col_theme.bg);
        SetTextColor((HDC)wp, tm_col_theme.text);
        return (LRESULT)tm_brush_bg;
    default:
        return DefWindowProcA(hwnd, msg, wp, lp);
    }
}

/*
 * Shows the "Run new task" window and waits until the user closes it.
 */
static void tm_run_dialog(void)
{
    HWND w, label, ok, cancel;
    MSG m;
    RECT r;
    int width = tm_px(420), height = tm_px(170);

    GetWindowRect(tm_main, &r);
    w = CreateWindowExA(WS_EX_DLGMODALFRAME, TM_RUN_CLASS, "Run new task",
                        WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
                        r.left + (r.right - r.left - width) / 2,
                        r.top + (r.bottom - r.top - height) / 2, width, height, tm_main, NULL,
                        tm_inst, NULL);
    if (w == NULL)
        return;
    tm_dark_title(w);
    label = CreateWindowExA(0, "STATIC",
                            "Type the name of a program, folder, document or Internet resource.",
                            WS_CHILD | WS_VISIBLE, tm_px(12), tm_px(12), width - tm_px(30),
                            tm_px(36), w, NULL, tm_inst, NULL);
    tm_run_edit = CreateWindowExA(WS_EX_CLIENTEDGE, "EDIT", "",
                                  WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL, tm_px(12),
                                  tm_px(52), width - tm_px(30), tm_px(24), w, NULL, tm_inst, NULL);
    ok = CreateWindowExA(0, "BUTTON", "OK", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON,
                         width - tm_px(190), tm_px(90), tm_px(80), tm_px(26), w, (HMENU)IDOK,
                         tm_inst, NULL);
    cancel = CreateWindowExA(0, "BUTTON", "Cancel", WS_CHILD | WS_VISIBLE | WS_TABSTOP,
                             width - tm_px(100), tm_px(90), tm_px(80), tm_px(26), w,
                             (HMENU)IDCANCEL, tm_inst, NULL);
    SendMessageA(label, WM_SETFONT, (WPARAM)tm_font, TRUE);
    SendMessageA(tm_run_edit, WM_SETFONT, (WPARAM)tm_font, TRUE);
    SendMessageA(ok, WM_SETFONT, (WPARAM)tm_font, TRUE);
    SendMessageA(cancel, WM_SETFONT, (WPARAM)tm_font, TRUE);
    SetFocus(tm_run_edit);

    EnableWindow(tm_main, FALSE);
    tm_run_done = FALSE;
    while (!tm_run_done && GetMessageA(&m, NULL, 0, 0) > 0) {
        if (!IsDialogMessageA(w, &m)) {
            TranslateMessage(&m);
            DispatchMessageA(&m);
        }
    }
    EnableWindow(tm_main, TRUE);
    SetActiveWindow(tm_main);
}

/*
 * Runs the command bar button with the given index (0, 1 or 2).
 */
static void tm_button(int index)
{
    const struct tm_row *sel = tm_selected();
    const char *label = tm_pages[tm_cur].buttons[index];

    if (label == NULL)
        return;
    if (strcmp(label, "Run new task") == 0) {
        tm_run_dialog();
    } else if (strcmp(label, "End task") == 0) {
        if (sel != NULL)
            tm_end_process(sel->pid, FALSE, 0);
    } else if (strcmp(label, "Efficiency mode") == 0) {
        if (sel != NULL && sel->pid != 0)
            tm_toggle_eco(sel->pid);
    } else if (tm_cur == TM_SERVICES && sel != NULL) {
        tm_service_command(sel->key, index);
    }
    tm_collect();
    tm_list_refresh();
}

/*
 * Shows the context menu of the Processes and Details pages.
 */
static void tm_context_menu(int x, int y)
{
    const struct tm_row *sel = tm_selected();
    HMENU menu, pri;
    size_t i;
    int cmd;
    POINT pt;

    if (sel == NULL || (tm_cur != TM_PROCESSES && tm_cur != TM_DETAILS))
        return;
    menu = CreatePopupMenu();
    AppendMenuA(menu, MF_STRING, TM_CMD_END, "End task");
    AppendMenuA(menu, MF_STRING, TM_CMD_END_TREE, "End process tree");
    pri = CreatePopupMenu();
    for (i = 0; i < sizeof tm_priorities / sizeof tm_priorities[0]; i++)
        AppendMenuA(pri, MF_STRING, TM_CMD_PRI_BASE + (UINT)i, tm_priorities[i].name);
    AppendMenuA(menu, MF_POPUP, (UINT_PTR)pri, "Set priority");
    {
        BOOL on = FALSE;
        DWORD k;
        for (k = 0; k < tm_procs.count; k++)
            if (tm_procs.procs[k].pid == sel->pid)
                on = tm_eco_get(sel->pid, tm_procs.procs[k].create);
        AppendMenuA(menu, MF_STRING | (on ? MF_CHECKED : 0), TM_CMD_ECO, "Efficiency mode");
    }
    if (x == -1 && y == -1) {
        RECT r;
        GetWindowRect(tm_list, &r);
        pt.x = r.left + tm_px(40);
        pt.y = r.top + tm_px(40);
    } else {
        pt.x = x;
        pt.y = y;
    }
    cmd = (int)TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, pt.x, pt.y, 0, tm_main, NULL);
    DestroyMenu(menu);
    if (cmd == TM_CMD_END || cmd == TM_CMD_END_TREE)
        tm_end_process(sel->pid, cmd == TM_CMD_END_TREE, 0);
    else if (cmd == TM_CMD_ECO)
        tm_toggle_eco(sel->pid);
    else if (cmd >= TM_CMD_PRI_BASE &&
             cmd < TM_CMD_PRI_BASE + (int)(sizeof tm_priorities / sizeof tm_priorities[0]))
        tm_set_priority(sel->pid, tm_priorities[cmd - TM_CMD_PRI_BASE].cls);
    if (cmd != 0) {
        tm_collect();
        tm_list_refresh();
    }
}

/* ---------------------------------------------------------------- */
/* Navigation pane                                                  */
/* ---------------------------------------------------------------- */

/*
 * Returns the height of one navigation item.
 */
static int tm_nav_item_h(void)
{
    return tm_px(40);
}

/*
 * Returns the index in tm_icon_sizes of the mask size that is nearest
 * to the icon size for the screen DPI (20 pixels at 96 DPI).
 */
static int tm_icon_size_index(void)
{
    int want = tm_px(20), best = 0, i;

    for (i = 1; i < TM_ICON_SIZES; i++) {
        int d = tm_icon_sizes[i] - want, bd = tm_icon_sizes[best] - want;
        if ((d < 0 ? -d : d) < (bd < 0 ? -bd : bd))
            best = i;
    }
    return best;
}

/*
 * Blends an icon mask into a 32-bit top-down DIB with the given color.
 * bits and width describe the DIB; height is its height in rows. x and
 * y are the top left corner. filled selects the filled style.
 */
static void tm_blend_icon(DWORD *bits, int width, int height, int x, int y, int icon,
                          BOOL filled, COLORREF color)
{
    int si = tm_icon_size_index();
    int size = tm_icon_sizes[si];
    const unsigned char *mask = tm_icons[icon][(filled ? TM_ICON_SIZES : 0) + si];
    int cr = GetRValue(color), cg = GetGValue(color), cb = GetBValue(color);
    int px, py;

    for (py = 0; py < size; py++) {
        int dy = y + py;
        if (dy < 0 || dy >= height)
            continue;
        for (px = 0; px < size; px++) {
            int dx = x + px, n = py * size + px;
            DWORD d;
            int a, r, g, b;
            if (dx < 0 || dx >= width)
                continue;
            a = ((n & 1) ? (mask[n / 2] & 0x0F) : (mask[n / 2] >> 4)) * 17;
            if (a == 0)
                continue;
            /* DIB pixels are 0x00RRGGBB. */
            d = bits[dy * width + dx];
            r = (int)((d >> 16) & 0xFF);
            g = (int)((d >> 8) & 0xFF);
            b = (int)(d & 0xFF);
            r = r + (cr - r) * a / 255;
            g = g + (cg - g) * a / 255;
            b = b + (cb - b) * a / 255;
            bits[dy * width + dx] = ((DWORD)r << 16) | ((DWORD)g << 8) | (DWORD)b;
        }
    }
}

/*
 * Paints the navigation pane: the menu button, the page items and the
 * accent bar of the current page.
 */
static void tm_nav_paint(HWND hwnd)
{
    PAINTSTRUCT ps;
    HDC wdc = BeginPaint(hwnd, &ps);
    RECT rc, r;
    HDC dc;
    HBITMAP bmp;
    HGDIOBJ obmp;
    BITMAPINFO bi;
    DWORD *bits = NULL;
    int i, h = tm_nav_item_h();
    int isz = tm_icon_sizes[tm_icon_size_index()];

    GetClientRect(hwnd, &rc);
    if (rc.right <= 0 || rc.bottom <= 0) {
        EndPaint(hwnd, &ps);
        return;
    }
    /* A 32-bit top-down DIB section, so that the icons can be blended
     * into its pixels. CreateDIBSection is in Windows 95. */
    memset(&bi, 0, sizeof bi);
    bi.bmiHeader.biSize = sizeof bi.bmiHeader;
    bi.bmiHeader.biWidth = rc.right;
    bi.bmiHeader.biHeight = -rc.bottom;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    dc = CreateCompatibleDC(wdc);
    bmp = CreateDIBSection(wdc, &bi, DIB_RGB_COLORS, (void **)&bits, NULL, 0);
    if (bmp == NULL || bits == NULL)
        bmp = CreateCompatibleBitmap(wdc, rc.right, rc.bottom), bits = NULL;
    obmp = SelectObject(dc, bmp);
    tm_fill(dc, &rc, tm_col_theme.bg);
    SetBkMode(dc, TRANSPARENT);

    for (i = 0; i < TM_PAGE_COUNT; i++) {
        int y = tm_px(48) + i * h;
        r.left = tm_px(4);
        r.right = rc.right - tm_px(4);
        r.top = y + tm_px(2);
        r.bottom = y + h - tm_px(2);
        if (i == (int)tm_cur) {
            RECT bar;
            tm_round_rect(dc, &r, tm_px(8), tm_col_theme.hover, tm_col_theme.hover);
            bar.left = r.left;
            bar.right = r.left + tm_px(3);
            bar.top = r.top + tm_px(10);
            bar.bottom = r.bottom - tm_px(10);
            tm_round_rect(dc, &bar, tm_px(3), tm_col_theme.accent, tm_col_theme.accent);
        }
        if (tm_nav_wide) {
            HGDIOBJ old = SelectObject(dc, tm_font);
            RECT t = r;
            t.left = tm_px(48);
            SetTextColor(dc, tm_col_theme.text);
            DrawTextA(dc, tm_pages[i].title, -1, &t,
                      DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
            SelectObject(dc, old);
        }
    }

    /* The icons: the menu button, then one for each page. The current
     * page has the filled style, as in Windows 11. */
    if (bits != NULL) {
        GdiFlush();
        tm_blend_icon(bits, rc.right, rc.bottom, tm_px(24) - isz / 2, tm_px(22) - isz / 2, 0,
                      FALSE, tm_col_theme.text);
        for (i = 0; i < TM_PAGE_COUNT; i++) {
            int y = tm_px(48) + i * h + h / 2;
            tm_blend_icon(bits, rc.right, rc.bottom, tm_px(24) - isz / 2, y - isz / 2,
                          tm_pages[i].icon, i == (int)tm_cur,
                          i == (int)tm_cur ? tm_col_theme.accent : tm_col_theme.text);
        }
    }

    BitBlt(wdc, 0, 0, rc.right, rc.bottom, dc, 0, 0, SRCCOPY);
    SelectObject(dc, obmp);
    DeleteObject(bmp);
    DeleteDC(dc);
    EndPaint(hwnd, &ps);
}

static void tm_show_page(enum tm_page page);
static void tm_layout(void);

/*
 * Window procedure of the navigation pane.
 */
static LRESULT CALLBACK tm_nav_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_PAINT:
        tm_nav_paint(hwnd);
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_LBUTTONDOWN: {
        int y = (short)HIWORD(lp);
        if (y < tm_px(44)) {
            tm_nav_wide = !tm_nav_wide;
            tm_layout();
        } else {
            int i = (y - tm_px(48)) / tm_nav_item_h();
            if (i >= 0 && i < TM_PAGE_COUNT)
                tm_show_page((enum tm_page)i);
        }
        return 0;
    }
    default:
        return DefWindowProcA(hwnd, msg, wp, lp);
    }
}

/* ---------------------------------------------------------------- */
/* Performance page                                                 */
/* ---------------------------------------------------------------- */

/*
 * Writes a rate with one decimal and a unit into buf: base is 1000 for
 * bits ("Kbps") or 1024 for bytes ("KB/s"). Values below the first
 * unit show as "0".
 */
static void tm_rate(double v, BOOL bits, char *buf)
{
    static const char *const bit_units[] = {"Kbps", "Mbps", "Gbps", "Tbps"};
    static const char *const byte_units[] = {"KB/s", "MB/s", "GB/s", "TB/s"};
    const char *const *units = bits ? bit_units : byte_units;
    double base = bits ? 1000.0 : 1024.0;
    unsigned long t;
    int u = 0;

    v /= base;
    while (v >= base && u < 3) {
        v /= base;
        u++;
    }
    t = (unsigned long)(v * 10.0 + 0.5);
    if (t == 0)
        sprintf(buf, "0 %s", units[u]);
    else if (t >= 1000)
        sprintf(buf, "%lu %s", t / 10UL, units[u]);
    else
        sprintf(buf, "%lu.%lu %s", t / 10UL, t % 10UL, units[u]);
}

/*
 * Returns the number of resource cards: CPU, memory, then the disks
 * and the network adapters.
 */
static int tm_card_count(void)
{
    return 2 + tm_nres;
}

/*
 * Returns the graph color of a card, as Windows 11 shows it. The CPU
 * uses the accent color (blue), memory uses purple, disks use green and
 * networks use orange.
 */
static COLORREF tm_card_color(int card)
{
    BOOL dark = GetRValue(tm_col_theme.content) < 128;
    if (card == 0)
        return tm_col_theme.accent;
    if (card == 1)
        return dark ? RGB(200, 120, 230) : RGB(139, 18, 174);
    if (tm_res[card - 2].kind == TM_RES_DISK)
        return dark ? RGB(120, 200, 70) : RGB(77, 166, 12);
    return dark ? RGB(230, 150, 70) : RGB(167, 79, 1);
}

/*
 * Returns a color between the graph color c and the content
 * background: one part c and three parts background.
 */
static COLORREF tm_light(COLORREF c)
{
    return RGB((GetRValue(c) + GetRValue(tm_col_theme.content) * 3) / 4,
               (GetGValue(c) + GetGValue(tm_col_theme.content) * 3) / 4,
               (GetBValue(c) + GetBValue(tm_col_theme.content) * 3) / 4);
}

/*
 * Calculates the points of a history in r. max is the value at the
 * top of r. pts must have TM_HISTORY entries.
 */
static void tm_graph_points(const RECT *r, const double *hist, double max, POINT *pts)
{
    int w = r->right - r->left, h = r->bottom - r->top, i;
    for (i = 0; i < TM_HISTORY; i++) {
        double v = max > 0.0 ? hist[i] / max : 0.0;
        if (v > 1.0)
            v = 1.0;
        if (v < 0.0)
            v = 0.0;
        pts[i].x = r->left + (w - 1) * i / (TM_HISTORY - 1);
        pts[i].y = r->bottom - 1 - (int)(v * (double)(h - 2));
    }
}

/*
 * Draws a history graph into r: a grid, a filled area and a line, in
 * the color c. max is the value at the top of the graph. If hist2 is
 * not NULL, the graph also shows it as a dashed line without fill
 * (for example the send rate of a network adapter).
 */
static void tm_draw_graph(HDC dc, const RECT *r, const double *hist, const double *hist2,
                          double max, BOOL grid, COLORREF c)
{
    POINT pts[TM_HISTORY + 2];
    HPEN line, gridpen, border;
    HBRUSH fill;
    HGDIOBJ op, ob;
    int w = r->right - r->left, h = r->bottom - r->top, i;

    tm_fill(dc, r, tm_col_theme.content);
    if (grid) {
        gridpen = CreatePen(PS_SOLID, 1, tm_col_theme.hover);
        op = SelectObject(dc, gridpen);
        for (i = 1; i < 10; i++) {
            MoveToEx(dc, r->left, r->top + h * i / 10, NULL);
            LineTo(dc, r->right, r->top + h * i / 10);
        }
        for (i = 1; i < 20; i++) {
            MoveToEx(dc, r->left + w * i / 20, r->top, NULL);
            LineTo(dc, r->left + w * i / 20, r->bottom);
        }
        SelectObject(dc, op);
        DeleteObject(gridpen);
    }
    tm_graph_points(r, hist, max, pts);
    pts[TM_HISTORY].x = r->right - 1;
    pts[TM_HISTORY].y = r->bottom - 1;
    pts[TM_HISTORY + 1].x = r->left;
    pts[TM_HISTORY + 1].y = r->bottom - 1;

    fill = CreateSolidBrush(tm_light(c));
    line = CreatePen(PS_NULL, 0, 0);
    ob = SelectObject(dc, fill);
    op = SelectObject(dc, line);
    Polygon(dc, pts, TM_HISTORY + 2);
    SelectObject(dc, ob);
    SelectObject(dc, op);
    DeleteObject(fill);
    DeleteObject(line);

    line = CreatePen(PS_SOLID, tm_px(1), c);
    op = SelectObject(dc, line);
    Polyline(dc, pts, TM_HISTORY);
    SelectObject(dc, op);
    DeleteObject(line);

    if (hist2 != NULL) {
        /* Windows 9x draws dashed pens only with a width of 1. */
        tm_graph_points(r, hist2, max, pts);
        line = CreatePen(PS_DOT, 1, c);
        op = SelectObject(dc, line);
        SetBkMode(dc, TRANSPARENT);
        Polyline(dc, pts, TM_HISTORY);
        SelectObject(dc, op);
        DeleteObject(line);
    }

    border = CreatePen(PS_SOLID, 1, c);
    op = SelectObject(dc, border);
    ob = SelectObject(dc, GetStockObject(NULL_BRUSH));
    Rectangle(dc, r->left, r->top, r->right, r->bottom);
    SelectObject(dc, op);
    SelectObject(dc, ob);
    DeleteObject(border);
}

/*
 * Writes one statistic: a small label and a large value below it.
 */
static void tm_draw_stat(HDC dc, int x, int y, const char *label, const char *value)
{
    HGDIOBJ old = SelectObject(dc, tm_font);
    RECT r;

    r.left = x;
    r.top = y;
    r.right = x + tm_px(200);
    r.bottom = y + tm_px(20);
    SetTextColor(dc, tm_col_theme.subtle);
    DrawTextA(dc, label, -1, &r, DT_LEFT | DT_SINGLELINE | DT_NOPREFIX);
    SelectObject(dc, tm_font_big);
    r.top += tm_px(18);
    r.bottom += tm_px(26);
    SetTextColor(dc, tm_col_theme.text);
    DrawTextA(dc, value, -1, &r, DT_LEFT | DT_SINGLELINE | DT_NOPREFIX);
    SelectObject(dc, old);
}

/*
 * Writes the labels of a graph: the name and the top value above it,
 * the time and "0" below it.
 */
static void tm_graph_labels(HDC dc, const RECT *g, const char *name, const char *top)
{
    HGDIOBJ of = SelectObject(dc, tm_font);
    RECT l = *g;

    SetTextColor(dc, tm_col_theme.subtle);
    l.top = g->top - tm_px(18);
    l.bottom = g->top;
    DrawTextA(dc, name, -1, &l, DT_LEFT | DT_SINGLELINE);
    DrawTextA(dc, top, -1, &l, DT_RIGHT | DT_SINGLELINE);
    l.top = g->bottom + tm_px(2);
    l.bottom = l.top + tm_px(18);
    DrawTextA(dc, "60 seconds", -1, &l, DT_LEFT | DT_SINGLELINE);
    DrawTextA(dc, "0", -1, &l, DT_RIGHT | DT_SINGLELINE);
    SelectObject(dc, of);
}

/*
 * Writes the second line of a resource card into buf, for example
 * "12%" or "S: 0 Kbps R: 8.0 Kbps".
 */
static void tm_card_text(int card, char *buf)
{
    char b[64], c[64];
    if (card == 0) {
        tm_pct(tm_cpu_now, buf);
    } else if (card == 1) {
        tm_bytes(tm_mem_used, b);
        tm_bytes(tm_mem_total, c);
        sprintf(buf, "%s / %s", b, c);
    } else {
        const struct tm_res *r = &tm_res[card - 2];
        if (r->kind == TM_RES_DISK && r->has_active) {
            unsigned long t = (unsigned long)(r->active + 0.5);
            sprintf(buf, "%lu%%", t);
        } else if (r->kind == TM_RES_DISK) {
            tm_rate(r->rate1 + r->rate2, FALSE, buf);
        } else {
            tm_rate(r->rate2, TRUE, b);
            tm_rate(r->rate1, TRUE, c);
            sprintf(buf, "S: %s R: %s", b, c);
        }
    }
}

/*
 * Draws the small graph of a resource card into r.
 */
static void tm_card_graph(HDC dc, const RECT *r, int card)
{
    COLORREF color = tm_card_color(card);
    if (card == 0) {
        tm_draw_graph(dc, r, tm_cpu_hist, NULL, 100.0, FALSE, color);
    } else if (card == 1) {
        tm_draw_graph(dc, r, tm_mem_hist, NULL, 100.0, FALSE, color);
    } else {
        const struct tm_res *res = &tm_res[card - 2];
        if (res->kind == TM_RES_DISK && res->has_active)
            tm_draw_graph(dc, r, res->hist, NULL, 100.0, FALSE, color);
        else
            tm_draw_graph(dc, r, res->hist1, res->hist2,
                          tm_res_scale(res->hist1, res->hist2,
                                       res->kind == TM_RES_NET ? 10000.0 : 102400.0),
                          FALSE, color);
    }
}

/*
 * Paints the details of a disk or network resource: the header, the
 * graphs and the statistics, at the right of the cards.
 */
static void tm_paint_res(HDC dc, const RECT *rc, const RECT *head, const struct tm_res *res,
                         COLORREF color)
{
    RECT g = *head, g2;
    char a[64], b[64];
    int x, y, step = tm_px(130);
    BOOL net = res->kind == TM_RES_NET;
    double scale = tm_res_scale(res->hist1, res->hist2, net ? 10000.0 : 102400.0);

    g.top = head->bottom + tm_px(20);
    g.bottom = rc->bottom - tm_px(150);
    if (g.bottom < g.top + tm_px(60))
        g.bottom = g.top + tm_px(60);
    if (!net && res->has_active) {
        /* Two graphs: the active time, and the transfer rate below it. */
        int total = g.bottom - g.top;
        g2 = g;
        g.bottom = g.top + total * 3 / 5;
        g2.top = g.bottom + tm_px(44);
        if (g2.top > g2.bottom - tm_px(30))
            g2.top = g2.bottom - tm_px(30);
        tm_graph_labels(dc, &g, "Active time", "100%");
        tm_draw_graph(dc, &g, res->hist, NULL, 100.0, TRUE, color);
        tm_rate(scale, FALSE, a);
        tm_graph_labels(dc, &g2, "Disk transfer rate", a);
        tm_draw_graph(dc, &g2, res->hist1, res->hist2, scale, TRUE, color);
        g = g2;
    } else {
        tm_rate(scale, net, a);
        tm_graph_labels(dc, &g, net ? "Throughput" : "Disk transfer rate", a);
        tm_draw_graph(dc, &g, res->hist1, res->hist2, scale, TRUE, color);
    }

    x = g.left;
    y = g.bottom + tm_px(30);
    if (net) {
        tm_rate(res->rate2, TRUE, a);
        tm_draw_stat(dc, x, y, "Send", a);
        tm_rate(res->rate1, TRUE, a);
        tm_draw_stat(dc, x + step, y, "Receive", a);
        if (res->capacity != 0) {
            tm_rate((double)res->capacity, TRUE, a);
            tm_draw_stat(dc, x + step * 2, y, "Link speed", a);
        }
        return;
    }
    if (res->has_active) {
        unsigned long t = (unsigned long)(res->active + 0.5);
        sprintf(a, "%lu%%", t);
        tm_draw_stat(dc, x, y, "Active time", a);
        x += step;
    }
    tm_rate(res->rate1, FALSE, a);
    tm_draw_stat(dc, x, y, "Read speed", a);
    tm_rate(res->rate2, FALSE, a);
    tm_draw_stat(dc, x + step, y, "Write speed", a);
    if (res->capacity != 0) {
        tm_bytes(res->capacity, b);
        tm_draw_stat(dc, x + step * 2, y, "Capacity", b);
    }
}

/*
 * Paints the Performance page: the resource cards at the left, and the
 * graph and statistics of the selected resource at the right.
 */
static void tm_perf_paint(HWND hwnd)
{
    PAINTSTRUCT ps;
    HDC wdc = BeginPaint(hwnd, &ps);
    RECT rc, r, g;
    HDC dc;
    HBITMAP bmp;
    HGDIOBJ obmp, of;
    char a[64], b[64], c[64], line[160];
    int card_w = tm_px(220), card_h = tm_px(64), i, ncards = tm_card_count();
    DWORD threads = 0, handles = 0;
    SYSTEM_INFO si;
    char cpu_name[160];
    const char *title;

    if (tm_perf_sel >= ncards)
        tm_perf_sel = 0;
    GetClientRect(hwnd, &rc);
    dc = CreateCompatibleDC(wdc);
    bmp = CreateCompatibleBitmap(wdc, rc.right > 0 ? rc.right : 1, rc.bottom > 0 ? rc.bottom : 1);
    obmp = SelectObject(dc, bmp);
    tm_fill(dc, &rc, tm_col_theme.content);
    SetBkMode(dc, TRANSPARENT);

    /* Cards. */
    for (i = 0; i < ncards; i++) {
        RECT card, mini, t;
        card.left = tm_px(8);
        card.right = card.left + card_w;
        card.top = tm_px(8) + i * (card_h + tm_px(6));
        card.bottom = card.top + card_h;
        if (i == tm_perf_sel)
            tm_round_rect(dc, &card, tm_px(8), tm_col_theme.hover, tm_col_theme.hover);
        mini.left = card.left + tm_px(8);
        mini.top = card.top + tm_px(10);
        mini.right = mini.left + tm_px(64);
        mini.bottom = card.bottom - tm_px(10);
        tm_card_graph(dc, &mini, i);
        t.left = mini.right + tm_px(10);
        t.right = card.right - tm_px(4);
        t.top = card.top + tm_px(12);
        t.bottom = t.top + tm_px(20);
        of = SelectObject(dc, tm_font_bold);
        SetTextColor(dc, tm_col_theme.text);
        DrawTextA(dc, i == 0 ? "CPU" : i == 1 ? "Memory" : tm_res[i - 2].title, -1, &t,
                  DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
        SelectObject(dc, tm_font);
        SetTextColor(dc, tm_col_theme.subtle);
        t.top += tm_px(20);
        t.bottom += tm_px(20);
        tm_card_text(i, a);
        DrawTextA(dc, a, -1, &t, DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
        SelectObject(dc, of);
    }

    /* Header of the selected resource. */
    r.left = card_w + tm_px(28);
    r.right = rc.right - tm_px(16);
    r.top = tm_px(8);
    r.bottom = r.top + tm_px(36);
    GetSystemInfo(&si);
    if (tm_perf_sel == 0) {
        title = "CPU";
        if (!nb_reg_string(HKEY_LOCAL_MACHINE, "HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0",
                           "ProcessorNameString", cpu_name, sizeof cpu_name, 0))
            sprintf(cpu_name, "x86 Family %u", (unsigned)si.wProcessorLevel);
    } else if (tm_perf_sel == 1) {
        title = "Memory";
        tm_bytes(tm_mem_total, cpu_name);
    } else {
        title = tm_res[tm_perf_sel - 2].title;
        lstrcpynA(cpu_name, tm_res[tm_perf_sel - 2].detail, sizeof cpu_name);
    }
    of = SelectObject(dc, tm_font_title);
    SetTextColor(dc, tm_col_theme.text);
    DrawTextA(dc, title, -1, &r, DT_LEFT | DT_SINGLELINE | DT_NOPREFIX);
    SelectObject(dc, tm_font);
    DrawTextA(dc, cpu_name, -1, &r,
              DT_RIGHT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
    SelectObject(dc, of);

    if (tm_perf_sel >= 2) {
        tm_paint_res(dc, &rc, &r, &tm_res[tm_perf_sel - 2], tm_card_color(tm_perf_sel));
        goto done;
    }

    g.left = r.left;
    g.right = r.right;
    g.top = r.bottom + tm_px(20);
    g.bottom = rc.bottom - tm_px(150);
    if (g.bottom < g.top + tm_px(60))
        g.bottom = g.top + tm_px(60);
    tm_graph_labels(dc, &g, tm_perf_sel == 0 ? "% Utilization" : "Memory usage", "100%");
    tm_draw_graph(dc, &g, tm_perf_sel == 0 ? tm_cpu_hist : tm_mem_hist, NULL, 100.0, TRUE,
                  tm_card_color(tm_perf_sel));

    /* Statistics. */
    for (i = 0; i < (int)tm_procs.count; i++) {
        threads += tm_procs.procs[i].nthreads;
        handles += tm_procs.procs[i].handles;
    }
    {
        int y = g.bottom + tm_px(30), x = g.left, step = tm_px(130);
        if (tm_perf_sel == 0) {
            ULONGLONG s = nb_uptime_ms() / 1000ULL;
            tm_pct(tm_cpu_now, a);
            tm_draw_stat(dc, x, y, "Utilization", a);
            sprintf(a, "%lu", (unsigned long)tm_procs.count);
            tm_draw_stat(dc, x + step, y, "Processes", a);
            sprintf(a, "%lu", (unsigned long)threads);
            tm_draw_stat(dc, x + step * 2, y, "Threads", a);
            if (tm_procs.detailed) {
                sprintf(a, "%lu", (unsigned long)handles);
                tm_draw_stat(dc, x + step * 3, y, "Handles", a);
            }
            sprintf(line, "%lu:%02lu:%02lu:%02lu", (unsigned long)(s / 86400ULL),
                    (unsigned long)((s / 3600ULL) % 24ULL), (unsigned long)((s / 60ULL) % 60ULL),
                    (unsigned long)(s % 60ULL));
            tm_draw_stat(dc, x, y + tm_px(56), "Up time", line);
            sprintf(a, "%lu", (unsigned long)si.dwNumberOfProcessors);
            tm_draw_stat(dc, x + step, y + tm_px(56), "Logical processors", a);
        } else {
            tm_bytes(tm_mem_used, a);
            tm_draw_stat(dc, x, y, "In use", a);
            tm_bytes(tm_mem_total - tm_mem_used, a);
            tm_draw_stat(dc, x + step, y, "Available", a);
            tm_bytes(tm_commit_used, b);
            tm_bytes(tm_commit_total, c);
            sprintf(a, "%s / %s", b, c);
            tm_draw_stat(dc, x + step * 2, y, "Committed", a);
        }
    }

done:
    BitBlt(wdc, 0, 0, rc.right, rc.bottom, dc, 0, 0, SRCCOPY);
    SelectObject(dc, obmp);
    DeleteObject(bmp);
    DeleteDC(dc);
    EndPaint(hwnd, &ps);
}

/*
 * Window procedure of the Performance page.
 */
static LRESULT CALLBACK tm_perf_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_PAINT:
        tm_perf_paint(hwnd);
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_LBUTTONDOWN: {
        int x = (short)LOWORD(lp), y = (short)HIWORD(lp);
        int card_h = tm_px(64) + tm_px(6);
        if (x < tm_px(230) && y >= tm_px(8)) {
            int i = (y - tm_px(8)) / card_h;
            if (i >= 0 && i < tm_card_count()) {
                tm_perf_sel = i;
                InvalidateRect(hwnd, NULL, FALSE);
            }
        }
        return 0;
    }
    default:
        return DefWindowProcA(hwnd, msg, wp, lp);
    }
}

/* ---------------------------------------------------------------- */
/* Main window                                                      */
/* ---------------------------------------------------------------- */

/*
 * Returns the width of the navigation pane.
 */
static int tm_nav_width(void)
{
    return tm_nav_wide ? tm_px(200) : tm_px(48);
}

/*
 * Returns the height of the command bar.
 */
static int tm_bar_height(void)
{
    return tm_px(56);
}

/*
 * Places the child windows for the current size of the main window.
 */
static void tm_layout(void)
{
    RECT rc;
    int nav, bar, x, i, bx;

    if (tm_main == NULL)
        return;
    GetClientRect(tm_main, &rc);
    nav = tm_nav_width();
    bar = tm_bar_height();
    MoveWindow(tm_nav, 0, 0, nav, rc.bottom, TRUE);
    x = nav;
    MoveWindow(tm_list, x, bar, rc.right - x, rc.bottom - bar, TRUE);
    MoveWindow(tm_perf, x, bar, rc.right - x, rc.bottom - bar, TRUE);

    /* Buttons from the right; the search box at the left of them. */
    bx = rc.right - tm_px(12);
    for (i = 2; i >= 0; i--) {
        const char *label = tm_pages[tm_cur].buttons[i];
        if (label == NULL) {
            ShowWindow(tm_btn[i], SW_HIDE);
            continue;
        }
        {
            HDC dc = GetDC(tm_main);
            HGDIOBJ of = SelectObject(dc, tm_font);
            SIZE sz;
            int w;
            GetTextExtentPoint32A(dc, label, lstrlenA(label), &sz);
            SelectObject(dc, of);
            ReleaseDC(tm_main, dc);
            w = sz.cx + tm_px(28);
            bx -= w;
            SetWindowTextA(tm_btn[i], label);
            MoveWindow(tm_btn[i], bx, tm_px(12), w, tm_px(32), TRUE);
            ShowWindow(tm_btn[i], SW_SHOW);
            bx -= tm_px(8);
        }
    }
    MoveWindow(tm_search, x + tm_px(180), tm_px(16), tm_px(220), tm_px(24), TRUE);
    ShowWindow(tm_search, tm_pages[tm_cur].ncols > 0 ? SW_SHOW : SW_HIDE);
    InvalidateRect(tm_main, NULL, TRUE);
    InvalidateRect(tm_nav, NULL, FALSE);
}

/*
 * Shows a page: sets the columns or the graph and refreshes the data.
 */
static void tm_show_page(enum tm_page page)
{
    tm_cur = page;
    tm_sort_col = -1;
    tm_sort_desc = FALSE;
    tm_sel_key[0] = '\0';
    if (tm_pages[page].ncols > 0) {
        ShowWindow(tm_perf, SW_HIDE);
        /* Only the Processes and Details pages show icons. */
        ListView_SetImageList(tm_list,
                              (page == TM_PROCESSES || page == TM_DETAILS) && tm_il_procs != NULL
                                  ? tm_il_procs
                                  : tm_il_spacer,
                              LVSIL_SMALL);
        tm_list_columns();
        tm_list_refresh();
        ShowWindow(tm_list, SW_SHOW);
    } else {
        ShowWindow(tm_list, SW_HIDE);
        ShowWindow(tm_perf, SW_SHOW);
        InvalidateRect(tm_perf, NULL, FALSE);
    }
    tm_layout();
}

/*
 * Paints the command bar: the page title.
 */
static void tm_main_paint(HWND hwnd)
{
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(hwnd, &ps);
    RECT rc, r;
    HGDIOBJ of;

    GetClientRect(hwnd, &rc);
    r = rc;
    r.left = tm_nav_width();
    r.bottom = tm_bar_height();
    tm_fill(dc, &r, tm_col_theme.bg);
    r.left += tm_px(16);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, tm_col_theme.text);
    of = SelectObject(dc, tm_font_title);
    DrawTextA(dc, tm_pages[tm_cur].title, -1, &r, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    if (tm_cur == TM_APPHISTORY) {
        /* "Resource usage since ..." after the title, as in Windows 11. */
        const SYSTEMTIME *t = tm_hist_since();
        char since[64];
        RECT tr = r;
        SIZE sz;
        GetTextExtentPoint32A(dc, tm_pages[tm_cur].title, (int)strlen(tm_pages[tm_cur].title),
                              &sz);
        tr.left += sz.cx + tm_px(16);
        sprintf(since, "Resource usage since %04u-%02u-%02u %02u:%02u", t->wYear, t->wMonth,
                t->wDay, t->wHour, t->wMinute);
        SelectObject(dc, tm_font);
        SetTextColor(dc, tm_col_theme.subtle);
        DrawTextA(dc, since, -1, &tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    }
    SelectObject(dc, of);
    EndPaint(hwnd, &ps);
}

/*
 * Draws a command bar button with rounded corners.
 */
static void tm_draw_button(const DRAWITEMSTRUCT *di)
{
    char text[64];
    RECT r = di->rcItem;
    BOOL pressed = (di->itemState & ODS_SELECTED) != 0;
    COLORREF fill = pressed ? tm_col_theme.hover : tm_col_theme.button;

    tm_fill(di->hDC, &r, tm_col_theme.bg);
    tm_round_rect(di->hDC, &r, tm_px(8), fill, tm_col_theme.hover);
    GetWindowTextA(di->hwndItem, text, sizeof text);
    SetBkMode(di->hDC, TRANSPARENT);
    SetTextColor(di->hDC, tm_col_theme.text);
    SelectObject(di->hDC, tm_font);
    DrawTextA(di->hDC, text, -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
}

/*
 * Handles the custom draw notice of the list view: header rows in bold
 * accent text, and theme colors.
 */
static LRESULT tm_list_custom_draw(NMLVCUSTOMDRAW *cd)
{
    switch (cd->nmcd.dwDrawStage) {
    case CDDS_PREPAINT:
        return CDRF_NOTIFYITEMDRAW;
    case CDDS_ITEMPREPAINT: {
        int i = (int)cd->nmcd.dwItemSpec;
        cd->clrText = tm_col_theme.text;
        cd->clrTextBk = tm_col_theme.content;
        if (i >= 0 && i < tm_nrows && tm_rows[i].header) {
            cd->clrText = tm_col_theme.accent;
            SelectObject(cd->nmcd.hdc, tm_font_bold);
            return CDRF_NEWFONT;
        }
        return CDRF_DODEFAULT;
    }
    default:
        return CDRF_DODEFAULT;
    }
}

/*
 * Creates the child windows of the main window.
 */
static void tm_create_children(HWND hwnd)
{
    int i;

    tm_nav = CreateWindowExA(0, TM_NAV_CLASS, "", WS_CHILD | WS_VISIBLE, 0, 0, 0, 0, hwnd, NULL,
                             tm_inst, NULL);
    tm_list = CreateWindowExA(0, WC_LISTVIEWA, "",
                              WS_CHILD | WS_TABSTOP | LVS_REPORT | LVS_SINGLESEL |
                                  LVS_SHOWSELALWAYS | LVS_SHAREIMAGELISTS,
                              0, 0, 0, 0, hwnd, (HMENU)TM_ID_LIST, tm_inst, NULL);
    /* LVS_EX_FULLROWSELECT needs comctl32 4.70; older versions ignore it. */
    SendMessageA(tm_list, LVM_SETEXTENDEDLISTVIEWSTYLE, 0,
                 LVS_EX_FULLROWSELECT | 0x00010000 /* LVS_EX_DOUBLEBUFFER */);
    {
        /* The row height of a report list view is at least the height
         * of its small images. An empty image list makes rows taller,
         * as in Windows 11. ImageList_Create is in Windows 95. */
        tm_il_spacer = ImageList_Create(1, tm_px(30), ILC_COLOR, 0, 1);
        if (tm_il_spacer != NULL)
            ListView_SetImageList(tm_list, tm_il_spacer, LVSIL_SMALL);
        /* The process icons have the same height, so that the rows of
         * all pages are the same. */
        tm_il_procs = tm_icons_create(tm_px(24), tm_px(30), tm_px(16), tm_col_theme.content);
    }
    ListView_SetBkColor(tm_list, tm_col_theme.content);
    ListView_SetTextBkColor(tm_list, tm_col_theme.content);
    ListView_SetTextColor(tm_list, tm_col_theme.text);
    SendMessageA(tm_list, WM_SETFONT, (WPARAM)tm_font, TRUE);

    tm_perf = CreateWindowExA(0, TM_PERF_CLASS, "", WS_CHILD, 0, 0, 0, 0, hwnd, NULL, tm_inst,
                              NULL);
    tm_search = CreateWindowExA(WS_EX_CLIENTEDGE, "EDIT", "",
                                WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL, 0, 0, 0, 0,
                                hwnd, (HMENU)TM_ID_SEARCH, tm_inst, NULL);
    SendMessageA(tm_search, WM_SETFONT, (WPARAM)tm_font, TRUE);
    /* EM_SETCUEBANNER (Vista and later) shows a hint in the empty box. */
    {
        WCHAR cue[] = L"Search";
        /* The text is always UTF-16, also with SendMessageA. */
        SendMessageA(tm_search, 0x1501 /* EM_SETCUEBANNER */, TRUE, (LPARAM)cue);
    }
    for (i = 0; i < 3; i++) {
        tm_btn[i] = CreateWindowExA(0, "BUTTON", "", WS_CHILD | BS_OWNERDRAW, 0, 0, 0, 0, hwnd,
                                    (HMENU)(UINT_PTR)(TM_ID_BTN1 + i), tm_inst, NULL);
        SendMessageA(tm_btn[i], WM_SETFONT, (WPARAM)tm_font, TRUE);
    }
}

/*
 * Window procedure of the main window.
 */
static LRESULT CALLBACK tm_main_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_CREATE:
        tm_main = hwnd;
        tm_create_children(hwnd);
        return 0;
    case WM_SIZE:
        tm_layout();
        return 0;
    case WM_GETMINMAXINFO: {
        MINMAXINFO *mm = (MINMAXINFO *)lp;
        mm->ptMinTrackSize.x = tm_px(640);
        mm->ptMinTrackSize.y = tm_px(400);
        return 0;
    }
    case WM_PAINT:
        tm_main_paint(hwnd);
        return 0;
    case WM_ERASEBKGND: {
        RECT rc;
        GetClientRect(hwnd, &rc);
        tm_fill((HDC)wp, &rc, tm_col_theme.bg);
        return 1;
    }
    case WM_CTLCOLOREDIT:
        SetBkColor((HDC)wp, tm_col_theme.button);
        SetTextColor((HDC)wp, tm_col_theme.text);
        return (LRESULT)tm_brush_content;
    case WM_DRAWITEM:
        tm_draw_button((const DRAWITEMSTRUCT *)lp);
        return TRUE;
    case WM_TIMER:
        if (wp == TM_TIMER) {
            tm_collect();
            if (tm_pages[tm_cur].ncols > 0) {
                /* Startup apps and users change seldom. */
                if (tm_cur == TM_PROCESSES || tm_cur == TM_DETAILS || tm_cur == TM_SERVICES ||
                    tm_cur == TM_APPHISTORY)
                    tm_list_refresh();
            } else {
                InvalidateRect(tm_perf, NULL, FALSE);
            }
        } else if (wp == TM_TEST_TIMER) {
            tm_test_ticks++;
            tm_perf_sel = (int)(tm_test_ticks % (unsigned long)tm_card_count());
            tm_show_page((enum tm_page)(tm_test_ticks % TM_PAGE_COUNT));
            if (tm_test_ticks == 2)
                tm_test_eco();
            if (tm_test_ticks == 3) {
                tm_nav_wide = FALSE;
                tm_layout();
            }
            if (tm_test_ticks >= tm_test_secs)
                DestroyWindow(hwnd);
        }
        return 0;
    case WM_COMMAND:
        if (LOWORD(wp) == TM_ID_SEARCH && HIWORD(wp) == EN_CHANGE) {
            GetWindowTextA(tm_search, tm_filter, sizeof tm_filter);
            tm_list_refresh();
        } else if (LOWORD(wp) >= TM_ID_BTN1 && LOWORD(wp) <= TM_ID_BTN3) {
            tm_button(LOWORD(wp) - TM_ID_BTN1);
        }
        return 0;
    case WM_CONTEXTMENU:
        if ((HWND)wp == tm_list)
            tm_context_menu((short)LOWORD(lp), (short)HIWORD(lp));
        return 0;
    case WM_NOTIFY: {
        NMHDR *nh = (NMHDR *)lp;
        if (nh->hwndFrom != tm_list)
            break;
        if (nh->code == NM_CUSTOMDRAW)
            return tm_list_custom_draw((NMLVCUSTOMDRAW *)lp);
        if (nh->code == LVN_COLUMNCLICK) {
            int c = ((NMLISTVIEW *)lp)->iSubItem;
            if (tm_sort_col == c)
                tm_sort_desc = !tm_sort_desc;
            else {
                tm_sort_col = c;
                tm_sort_desc = tm_pages[tm_cur].cols[c].numeric;
            }
            tm_list_refresh();
        } else if (nh->code == LVN_ITEMCHANGED) {
            NMLISTVIEW *nv = (NMLISTVIEW *)lp;
            if ((nv->uNewState & LVIS_SELECTED) && nv->iItem >= 0 && nv->iItem < tm_nrows)
                lstrcpynA(tm_sel_key, tm_rows[nv->iItem].key, sizeof tm_sel_key);
        } else if (nh->code == LVN_KEYDOWN) {
            if (((NMLVKEYDOWN *)lp)->wVKey == VK_DELETE &&
                (tm_cur == TM_PROCESSES || tm_cur == TM_DETAILS)) {
                const struct tm_row *sel = tm_selected();
                if (sel != NULL) {
                    tm_end_process(sel->pid, FALSE, 0);
                    tm_collect();
                    tm_list_refresh();
                }
            }
        }
        return 0;
    }
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    default:
        break;
    }
    return DefWindowProcA(hwnd, msg, wp, lp);
}

/*
 * Registers the window classes. Returns FALSE on failure.
 */
static BOOL tm_register(void)
{
    WNDCLASSA wc;

    memset(&wc, 0, sizeof wc);
    wc.hInstance = tm_inst;
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);

    wc.lpfnWndProc = tm_main_proc;
    wc.lpszClassName = TM_CLASS;
    wc.hIcon = LoadIcon(NULL, IDI_APPLICATION);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    if (!RegisterClassA(&wc))
        return FALSE;

    wc.style = 0;
    wc.hIcon = NULL;
    wc.lpfnWndProc = tm_nav_proc;
    wc.lpszClassName = TM_NAV_CLASS;
    if (!RegisterClassA(&wc))
        return FALSE;

    wc.lpfnWndProc = tm_perf_proc;
    wc.lpszClassName = TM_PERF_CLASS;
    if (!RegisterClassA(&wc))
        return FALSE;

    wc.lpfnWndProc = tm_run_proc;
    wc.lpszClassName = TM_RUN_CLASS;
    wc.hbrBackground = tm_brush_bg;
    return RegisterClassA(&wc) != 0;
}

/*
 * Makes the fonts. Uses Segoe UI where Windows has it, else Tahoma or
 * MS Sans Serif.
 */
static void tm_fonts(void)
{
    static const char *const ui[] = {"Segoe UI", "Tahoma", "MS Sans Serif", NULL};
    static const char *const ui_bold[] = {"Segoe UI Semibold", "Segoe UI", "Tahoma",
                                          "MS Sans Serif", NULL};
    tm_font = tm_make_font(ui, 9, FW_NORMAL);
    tm_font_bold = tm_make_font(ui_bold, 9, FW_SEMIBOLD);
    tm_font_title = tm_make_font(ui_bold, 14, FW_SEMIBOLD);
    tm_font_big = tm_make_font(ui_bold, 12, FW_SEMIBOLD);
}

/*
 * Entry function of the "taskmgr" applet. Creates the window and runs
 * the message loop. Returns 0 when the user closes the window.
 */
int nb_applet_taskmgr(int argc, char **argv)
{
    typedef BOOL(WINAPI * dpi_fn)(void);
    typedef BOOL(WINAPI * init_ex_fn)(const INITCOMMONCONTROLSEX *);
    dpi_fn set_dpi = (dpi_fn)(void *)nb_proc("user32.dll", "SetProcessDPIAware");
    init_ex_fn init_ex = (init_ex_fn)(void *)nb_proc("comctl32.dll", "InitCommonControlsEx");
    struct nb_getopt g;
    enum tm_page start = TM_PROCESSES;
    unsigned long secs = 0;
    HWND hwnd;
    HDC dc;
    MSG m;
    int c, i;

    memset(&g, 0, sizeof g);
    while ((c = nb_getopt(argc, argv, "p:r:s:h?", &g)) != -1) {
        if (c == 'p') {
            /* -page NAME: nb_getopt reads "-p" and "age" as its argument;
             * the name is then the next argument. */
            const char *name = g.arg;
            if (_stricmp(name, "age") == 0 && g.index < argc)
                name = argv[g.index++];
            for (i = 0; i < TM_PAGE_COUNT; i++)
                if (_stricmp(name, tm_pages[i].name) == 0)
                    start = (enum tm_page)i;
        } else if (c == 'r') {
            /* -resource N: the card that the Performance page selects. */
            const char *v = g.arg;
            unsigned long n = 0;
            if (_stricmp(v, "esource") == 0 && g.index < argc)
                v = argv[g.index++];
            if (nb_parse_ulong(v, &n))
                tm_perf_sel = (int)n;
        } else if (c == 's') {
            const char *v = g.arg;
            if (_stricmp(v, "elftest") == 0 && g.index < argc)
                v = argv[g.index++];
            if (!nb_parse_ulong(v, &secs))
                secs = 5;
        } else {
            fprintf(stderr, "Usage: taskmgr [-page name] [-resource n] [-selftest seconds]\n");
            return c == 'h' ? 0 : 1;
        }
    }

    if (set_dpi != NULL)
        set_dpi();
    dc = GetDC(NULL);
    tm_dpi = GetDeviceCaps(dc, LOGPIXELSY);
    ReleaseDC(NULL, dc);
    if (tm_dpi <= 0)
        tm_dpi = 96;

    if (init_ex != NULL) {
        INITCOMMONCONTROLSEX icc;
        icc.dwSize = sizeof icc;
        icc.dwICC = ICC_LISTVIEW_CLASSES;
        init_ex(&icc);
    } else {
        InitCommonControls();
    }
    tm_inst = GetModuleHandleA(NULL);
    tm_load_theme();
    tm_brush_bg = CreateSolidBrush(tm_col_theme.bg);
    tm_brush_content = CreateSolidBrush(tm_col_theme.button);
    tm_fonts();
    nb_enable_privilege("SeDebugPrivilege");
    if (!tm_register()) {
        nb_win_error("taskmgr", "cannot register the window classes", GetLastError());
        return 1;
    }

    /* Two snapshots, so that the first CPU values are correct. */
    tm_nres = tm_res_init(tm_res, TM_MAXRES);
    tm_collect();
    Sleep(100);
    tm_collect();

    hwnd = CreateWindowExA(0, TM_CLASS, "Task Manager", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                           CW_USEDEFAULT, CW_USEDEFAULT, tm_px(980), tm_px(640), NULL, NULL,
                           tm_inst, NULL);
    if (hwnd == NULL) {
        nb_win_error("taskmgr", "cannot create the window", GetLastError());
        return 1;
    }
    tm_dark_title(hwnd);
    tm_show_page(start);
    ShowWindow(hwnd, SW_SHOWNORMAL);
    UpdateWindow(hwnd);
    SetTimer(hwnd, TM_TIMER, 1000, NULL);
    if (secs > 0) {
        tm_test_secs = secs;
        SetTimer(hwnd, TM_TEST_TIMER, 1000, NULL);
    }

    while (GetMessageA(&m, NULL, 0, 0) > 0) {
        TranslateMessage(&m);
        DispatchMessageA(&m);
    }

    tm_icons_destroy();
    if (tm_il_spacer != NULL)
        ImageList_Destroy(tm_il_spacer);
    nb_proc_free(&tm_procs);
    nb_free(tm_prev);
    nb_free(tm_cpu_pct);
    nb_free(tm_rows);
    DeleteObject(tm_brush_bg);
    DeleteObject(tm_brush_content);
    if (tm_test_failed) {
        fprintf(stderr, "taskmgr: a self-test check failed\n");
        return 3;
    }
    return 0;
}
