/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * watch.cpp - The "watch" applet. Runs a command again and again and
 * shows its output on a clear screen, as watch does on Linux.
 *
 * Usage: watch [-n seconds] [-c count] [-t] [-b] [-e] command [args ...]
 *   -n  Wait this number of seconds between the runs. Tenths are
 *       accepted, for example 0.5. The default is 2.
 *   -c  Stop after this number of runs. The default is until CTRL+C.
 *   -t  Do not show the title line.
 *   -b  Do not clear the screen (for a log or a pipe).
 *   -e  Stop if the command gives an exit code that is not 0.
 *
 * If the first word of the command is a neobox applet, watch runs
 * neobox with it. Else watch runs the command through the command
 * interpreter (COMSPEC), so that built-in commands such as dir operate.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbutil.h"

static volatile LONG wt_stop;

/*
 * Console control handler. CTRL+C stops watch after the current run.
 */
static BOOL WINAPI wt_ctrl(DWORD type)
{
    if (type == CTRL_C_EVENT || type == CTRL_BREAK_EVENT) {
        wt_stop = 1;
        return TRUE;
    }
    return FALSE;
}

/*
 * Clears the console screen and puts the cursor at the top left. Does
 * nothing if the output is not a console.
 */
static void wt_clear(void)
{
    HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
    CONSOLE_SCREEN_BUFFER_INFO info;
    COORD home = {0, 0};
    DWORD done;

    if (!GetConsoleScreenBufferInfo(out, &info))
        return;
    FillConsoleOutputCharacterA(out, ' ', (DWORD)info.dwSize.X * (DWORD)info.dwSize.Y, home,
                                &done);
    FillConsoleOutputAttribute(out, info.wAttributes, (DWORD)info.dwSize.X * info.dwSize.Y,
                               home, &done);
    SetConsoleCursorPosition(out, home);
}

/*
 * Adds an argument to the command line cmd (size bytes), with quotes
 * if it has a space. Returns FALSE if the line becomes too long.
 */
static BOOL wt_add_arg(char *cmd, size_t size, const char *arg)
{
    size_t len = strlen(cmd), alen = strlen(arg);
    BOOL quote = alen == 0 || strchr(arg, ' ') != NULL || strchr(arg, '\t') != NULL;

    if (len + alen + 4 >= size)
        return FALSE;
    if (len > 0)
        cmd[len++] = ' ';
    if (quote)
        cmd[len++] = '"';
    memcpy(cmd + len, arg, alen);
    len += alen;
    if (quote)
        cmd[len++] = '"';
    cmd[len] = '\0';
    return TRUE;
}

/*
 * Runs the command line cmd and waits for it. Returns its exit code,
 * or (DWORD)-1 if it cannot start.
 */
static DWORD wt_run(char *cmd)
{
    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    DWORD code = (DWORD)-1;

    memset(&si, 0, sizeof si);
    si.cb = sizeof si;
    fflush(stdout);
    if (!CreateProcessA(NULL, cmd, NULL, NULL, TRUE, 0, NULL, NULL, &si, &pi)) {
        nb_win_error("watch", "cannot start the command", GetLastError());
        return (DWORD)-1;
    }
    WaitForSingleObject(pi.hProcess, INFINITE);
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return code;
}

/*
 * Converts "2" or "0.5" into milliseconds. Returns FALSE if the text
 * is not such a number.
 */
static BOOL wt_seconds(const char *text, DWORD *ms)
{
    unsigned long whole = 0, tenths = 0;
    const char *p = text;

    if (*p < '0' || *p > '9')
        return FALSE;
    while (*p >= '0' && *p <= '9')
        whole = whole * 10 + (unsigned long)(*p++ - '0');
    if (*p == '.') {
        p++;
        if (*p >= '0' && *p <= '9')
            tenths = (unsigned long)(*p++ - '0');
        while (*p >= '0' && *p <= '9')
            p++;
    }
    if (*p != '\0' || whole > 86400)
        return FALSE;
    *ms = whole * 1000 + tenths * 100;
    return TRUE;
}

/*
 * Entry function of the "watch" applet.
 */
int nb_applet_watch(int argc, char **argv)
{
    struct nb_getopt go;
    DWORD interval = 2000, code = 0;
    unsigned long count = 0, n, run;
    BOOL title = TRUE, clear = TRUE, stop_on_error = FALSE, bad = FALSE, applet = FALSE;
    static char cmd[8192], shown[1024];
    int c, i;

    memset(&go, 0, sizeof go);
    while ((c = nb_getopt(argc, argv, "n:c:tbe", &go)) != -1) {
        if (c == 'n')
            bad = !wt_seconds(go.arg, &interval) || bad;
        else if (c == 'c' && nb_parse_ulong(go.arg, &n))
            count = n;
        else if (c == 't')
            title = FALSE;
        else if (c == 'b')
            clear = FALSE;
        else if (c == 'e')
            stop_on_error = TRUE;
        else
            bad = TRUE;
    }
    if (bad || go.index >= argc) {
        fprintf(stderr, "Usage: watch [-n seconds] [-c count] [-t] [-b] [-e] command [args]\n"
                        "  -n  Seconds between the runs (default 2).\n"
                        "  -c  Stop after this number of runs.\n"
                        "  -t  No title line.   -b  Do not clear the screen.\n"
                        "  -e  Stop when the command fails.\n");
        return 2;
    }

    for (i = 0; nb_applets[i].name != NULL; i++)
        if (lstrcmpiA(nb_applets[i].name, argv[go.index]) == 0)
            applet = TRUE;
    cmd[0] = shown[0] = '\0';
    if (applet) {
        char self[MAX_PATH];
        GetModuleFileNameA(NULL, self, sizeof self);
        wt_add_arg(cmd, sizeof cmd, self);
    } else {
        char comspec[MAX_PATH];
        if (GetEnvironmentVariableA("COMSPEC", comspec, sizeof comspec) == 0)
            lstrcpyA(comspec, nb_is_win9x() ? "command.com" : "cmd.exe");
        wt_add_arg(cmd, sizeof cmd, comspec);
        wt_add_arg(cmd, sizeof cmd, "/c");
    }
    for (i = go.index; i < argc; i++) {
        if (!wt_add_arg(cmd, sizeof cmd, argv[i]) || !wt_add_arg(shown, sizeof shown, argv[i])) {
            fprintf(stderr, "watch: the command is too long\n");
            return 2;
        }
    }

    wt_stop = 0;
    SetConsoleCtrlHandler(wt_ctrl, TRUE);
    for (run = 0; !wt_stop && (count == 0 || run < count); run++) {
        static char line[8192];
        DWORD waited;

        if (clear)
            wt_clear();
        if (title) {
            SYSTEMTIME st;
            GetLocalTime(&st);
            printf("Every %lu.%lus: %s    %04u-%02u-%02u %02u:%02u:%02u\n\n",
                   (unsigned long)(interval / 1000), (unsigned long)(interval % 1000 / 100),
                   shown, st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
        }
        /* CreateProcess can change the command line: use a copy. */
        lstrcpynA(line, cmd, sizeof line);
        code = wt_run(line);
        if (code == (DWORD)-1 || (stop_on_error && code != 0))
            break;
        if (count != 0 && run + 1 >= count)
            break;
        for (waited = 0; waited < interval && !wt_stop; waited += 100)
            Sleep(interval - waited < 100 ? interval - waited : 100);
    }
    SetConsoleCtrlHandler(wt_ctrl, FALSE);
    return code == (DWORD)-1 ? 1 : (int)code;
}
