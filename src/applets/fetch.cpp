/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * fetch.cpp - The "fetch" applet. Shows a short summary of this
 * computer next to a logo, as neofetch does on Linux: the user and
 * host, the version of Windows, the kernel version, the uptime, the
 * shell, the screen, the processor, the graphics adapter, the memory
 * and the system disk.
 *
 * Usage: fetch [-n] [-l]
 *   -n  Do not use colours.
 *   -l  Do not show the logo.
 *
 * The applet uses colours only if the output goes to a console.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbproc.h"
#include "../lib/nbutil.h"

#define FT_MAX_LINES 20
#define FT_LOGO_LINES 11

/* The logo: a program window with a title bar. */
static const char *const ft_logo[FT_LOGO_LINES] = {
    " .------------------------. ",
    " | o o o         neobox   | ",
    " |========================| ",
    " |  ########   ########   | ",
    " |  ########   ########   | ",
    " |  ########   ########   | ",
    " |                        | ",
    " |  ########   ########   | ",
    " |  ########   ########   | ",
    " |  ########   ########   | ",
    " '------------------------' ",
};

/* One line of the summary: a label (can be empty) and a value. */
struct ft_line {
    char label[16];
    char value[192];
};

/* The summary and the output settings. */
static struct {
    struct ft_line lines[FT_MAX_LINES];
    int count;
    HANDLE out;
    BOOL color;
    WORD normal;
} ft;

/*
 * Adds a line to the summary.
 */
static void ft_add(const char *label, const char *value)
{
    if (ft.count >= FT_MAX_LINES)
        return;
    lstrcpynA(ft.lines[ft.count].label, label, sizeof ft.lines[0].label);
    lstrcpynA(ft.lines[ft.count].value, value, sizeof ft.lines[0].value);
    ft.count++;
}

/*
 * Sets the console text colour attr. Does nothing without colours.
 */
static void ft_color(WORD attr)
{
    if (ft.color) {
        fflush(stdout);
        SetConsoleTextAttribute(ft.out, attr);
    }
}

/*
 * Writes the uptime in milliseconds as "2 days, 3 hours, 4 mins" into
 * buf.
 */
static void ft_uptime(ULONGLONG ms, char *buf)
{
    unsigned long mins = (unsigned long)(ms / 60000), days = mins / 1440, hours = (mins / 60) % 24;

    mins %= 60;
    buf[0] = '\0';
    if (days)
        sprintf(buf + strlen(buf), "%lu day%s, ", days, days == 1 ? "" : "s");
    if (days || hours)
        sprintf(buf + strlen(buf), "%lu hour%s, ", hours, hours == 1 ? "" : "s");
    sprintf(buf + strlen(buf), "%lu min%s", mins, mins == 1 ? "" : "s");
}

/*
 * Writes the name of the parent process (usually the shell) into buf.
 */
static void ft_shell(char *buf, size_t size)
{
    struct nb_proclist pl;
    DWORD me = GetCurrentProcessId(), parent = 0, i;

    lstrcpynA(buf, "", (int)size);
    if (nb_proc_snapshot(&pl, FALSE) != 0)
        return;
    for (i = 0; i < pl.count; i++)
        if (pl.procs[i].pid == me)
            parent = pl.procs[i].ppid;
    for (i = 0; i < pl.count && parent != 0; i++)
        if (pl.procs[i].pid == parent) {
            lstrcpynA(buf, pl.procs[i].name, (int)size);
            break;
        }
    nb_proc_free(&pl);
}

/*
 * Collects the summary lines.
 */
static void ft_collect(void)
{
    const struct nb_os *os = nb_os_version();
    char buf[256], a[64], b[64];
    DWORD size;
    REGSAM sam = nb_is_64bit_os() ? 0x0100 : 0;
    SYSTEM_INFO si;

    {
        char user[128], host[128];
        size = sizeof user;
        if (!GetUserNameA(user, &size))
            lstrcpyA(user, "user");
        size = sizeof host;
        if (!GetComputerNameA(host, &size))
            lstrcpyA(host, "host");
        sprintf(buf, "%s@%s", user, host);
        ft_add("", buf);
        memset(buf, '-', strlen(buf));
        ft_add("", buf);
    }

    a[0] = b[0] = '\0';
    if (nb_is_win9x()) {
        nb_reg_string(HKEY_LOCAL_MACHINE, "SOFTWARE\\Microsoft\\Windows\\CurrentVersion",
                      "ProductName", a, sizeof a, 0);
    } else {
        nb_reg_string(HKEY_LOCAL_MACHINE, "SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion",
                      "ProductName", a, sizeof a, sam);
        if (!nb_reg_string(HKEY_LOCAL_MACHINE, "SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion",
                           "DisplayVersion", b, sizeof b, sam))
            nb_reg_string(HKEY_LOCAL_MACHINE, "SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion",
                          "ReleaseId", b, sizeof b, sam);
        /* Windows 11 still has "Windows 10" in ProductName. */
        if (os->major == 10 && os->build >= 22000 && strncmp(a, "Windows 10", 10) == 0)
            a[9] = '1';
    }
    sprintf(buf, "%s%s%s %s", a[0] ? a : "Windows", b[0] ? " " : "", b,
            nb_is_64bit_os() ? "x86_64" : "x86");
    ft_add("OS", buf);
    sprintf(buf, "%s %lu.%lu.%lu%s%s", nb_is_win9x() ? "Windows 9x" : "Windows NT",
            (unsigned long)os->major, (unsigned long)os->minor, (unsigned long)os->build,
            os->csd[0] ? " " : "", os->csd);
    ft_add("Kernel", buf);
    ft_uptime(nb_uptime_ms(), buf);
    ft_add("Uptime", buf);
    ft_shell(buf, sizeof buf);
    if (buf[0])
        ft_add("Shell", buf);

    {
        HDC dc = GetDC(NULL);
        int hz = dc ? GetDeviceCaps(dc, VREFRESH) : 0;
        int bits = dc ? GetDeviceCaps(dc, BITSPIXEL) : 0;
        if (dc)
            ReleaseDC(NULL, dc);
        sprintf(buf, "%dx%d", GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN));
        if (hz > 1)
            sprintf(buf + strlen(buf), " @ %d Hz", hz);
        if (bits > 0)
            sprintf(buf + strlen(buf), ", %d-bit", bits);
        ft_add("Resolution", buf);
    }

    GetSystemInfo(&si);
    a[0] = '\0';
    nb_reg_string(HKEY_LOCAL_MACHINE, "HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0",
                  "ProcessorNameString", a, sizeof a, 0);
    if (a[0] == '\0')
        nb_reg_string(HKEY_LOCAL_MACHINE, "HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0",
                      "Identifier", a, sizeof a, 0);
    {
        const char *p = a;
        while (*p == ' ')
            p++;
        sprintf(buf, "%s (%lu)", p[0] ? p : "?", (unsigned long)si.dwNumberOfProcessors);
        ft_add("CPU", buf);
    }

    {
        typedef BOOL(WINAPI * enum_fn)(LPCSTR, DWORD, PDISPLAY_DEVICEA, DWORD);
        enum_fn en = (enum_fn)(void *)nb_proc("user32.dll", "EnumDisplayDevicesA");
        DISPLAY_DEVICEA dd;
        DWORD i;
        for (i = 0; en != NULL && i < 16; i++) {
            memset(&dd, 0, sizeof dd);
            dd.cb = sizeof dd;
            if (!en(NULL, i, &dd, 0))
                break;
            if (dd.StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE) {
                ft_add("GPU", dd.DeviceString);
                break;
            }
        }
    }

    {
        typedef BOOL(WINAPI * mem_ex_fn)(MEMORYSTATUSEX *);
        mem_ex_fn ex = (mem_ex_fn)(void *)nb_proc("kernel32.dll", "GlobalMemoryStatusEx");
        ULONGLONG total, avail;
        if (ex != NULL) {
            MEMORYSTATUSEX ms;
            ms.dwLength = sizeof ms;
            ex(&ms);
            total = ms.ullTotalPhys;
            avail = ms.ullAvailPhys;
        } else {
            MEMORYSTATUS ms;
            ms.dwLength = sizeof ms;
            GlobalMemoryStatus(&ms);
            total = ms.dwTotalPhys;
            avail = ms.dwAvailPhys;
        }
        sprintf(buf, "%s MiB / %s MiB (%lu%%)", nb_format_u64((total - avail) >> 20, a, FALSE),
                nb_format_u64(total >> 20, b, FALSE),
                total ? (unsigned long)((total - avail) * 100 / total) : 0UL);
        ft_add("Memory", buf);
    }

    {
        typedef BOOL(WINAPI * free_ex_fn)(LPCSTR, PULARGE_INTEGER, PULARGE_INTEGER,
                                          PULARGE_INTEGER);
        free_ex_fn fex = (free_ex_fn)(void *)nb_proc("kernel32.dll", "GetDiskFreeSpaceExA");
        char root[MAX_PATH], fs[32], label[16];
        ULARGE_INTEGER avail, total, freeb;
        GetWindowsDirectoryA(root, sizeof root);
        root[3] = '\0';
        if (!GetVolumeInformationA(root, NULL, 0, NULL, NULL, NULL, fs, sizeof fs))
            fs[0] = '\0';
        if (fex != NULL && fex(root, &avail, &total, &freeb) && total.QuadPart > 0) {
            ULONGLONG used = total.QuadPart - freeb.QuadPart;
            sprintf(buf, "%s GiB / %s GiB (%lu%%)%s%s", nb_format_u64(used >> 30, a, FALSE),
                    nb_format_u64(total.QuadPart >> 30, b, FALSE),
                    (unsigned long)(used * 100 / total.QuadPart), fs[0] ? " - " : "", fs);
            sprintf(label, "Disk (%c:)", root[0]);
            ft_add(label, buf);
        }
    }
}

/*
 * Writes the logo line i (or spaces after the logo) and the summary
 * line i.
 */
static void ft_print_line(int i, BOOL logo)
{
    if (logo) {
        ft_color(FOREGROUND_BLUE | FOREGROUND_GREEN | FOREGROUND_INTENSITY);
        fputs(i < FT_LOGO_LINES ? ft_logo[i] : "                            ", stdout);
        ft_color(ft.normal);
        fputs("  ", stdout);
    }
    if (i < ft.count) {
        const struct ft_line *l = &ft.lines[i];
        if (l->label[0]) {
            ft_color(FOREGROUND_BLUE | FOREGROUND_GREEN | FOREGROUND_INTENSITY);
            fputs(l->label, stdout);
            ft_color(ft.normal);
            fputs(": ", stdout);
        } else if (i == 0) {
            ft_color(FOREGROUND_GREEN | FOREGROUND_INTENSITY);
        }
        fputs(l->value, stdout);
        ft_color(ft.normal);
    }
    fputs("\n", stdout);
}

/*
 * Writes the two rows of colour blocks. Without colours, writes
 * nothing.
 */
static void ft_print_palette(BOOL logo)
{
    int row, i;

    if (!ft.color)
        return;
    for (row = 0; row < 2; row++) {
        if (logo)
            fputs("                              ", stdout);
        for (i = 0; i < 8; i++) {
            WORD attr = (WORD)(((i & 1) ? BACKGROUND_RED : 0) | ((i & 2) ? BACKGROUND_GREEN : 0) |
                               ((i & 4) ? BACKGROUND_BLUE : 0) |
                               (row ? BACKGROUND_INTENSITY : 0));
            ft_color(attr);
            fputs("   ", stdout);
        }
        ft_color(ft.normal);
        fputs("\n", stdout);
    }
}

/*
 * Entry function of the "fetch" applet.
 */
int nb_applet_fetch(int argc, char **argv)
{
    struct nb_getopt go;
    BOOL logo = TRUE, color = TRUE, bad = FALSE;
    CONSOLE_SCREEN_BUFFER_INFO info;
    int c, i, lines;

    memset(&go, 0, sizeof go);
    memset(&ft, 0, sizeof ft);
    while ((c = nb_getopt(argc, argv, "nl", &go)) != -1) {
        if (c == 'n')
            color = FALSE;
        else if (c == 'l')
            logo = FALSE;
        else
            bad = TRUE;
    }
    if (bad || go.index < argc) {
        fprintf(stderr, "Usage: fetch [-n] [-l]\n"
                        "  -n  Do not use colours.\n"
                        "  -l  Do not show the logo.\n");
        return 2;
    }
    ft.out = GetStdHandle(STD_OUTPUT_HANDLE);
    if (color && GetConsoleScreenBufferInfo(ft.out, &info)) {
        ft.color = TRUE;
        ft.normal = info.wAttributes;
    }
    ft_collect();
    lines = ft.count + 1;
    if (logo && lines < FT_LOGO_LINES)
        lines = FT_LOGO_LINES;
    printf("\n");
    for (i = 0; i < lines; i++)
        ft_print_line(i, logo);
    ft_print_palette(logo);
    printf("\n");
    return 0;
}
