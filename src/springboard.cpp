/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * springboard.cpp - A small program that starts one neobox applet.
 *
 * The build makes one springboard for each applet, for example
 * uptime.exe. The build sets the applet name with -DNB_APPLET="uptime".
 *
 * The springboard does these steps:
 *   1. It finds neobox.exe in its own directory.
 *   2. It starts "neobox.exe APPLET ARGUMENTS", with the same console
 *      and the same standard handles.
 *   3. It waits for neobox.exe to stop, and returns its exit code.
 *
 * For a window applet, the build also sets -DNB_GUI and makes a Windows
 * (not a console) program. The springboard then starts neobox.exe
 * without a console window (DETACHED_PROCESS).
 *
 * If neobox.exe has the window mode, the build sets -DNB_HAVE_GUI. If
 * the user starts such a springboard without arguments from Explorer
 * (the springboard then has a new console of its own), the springboard
 * hides the console and starts "neobox.exe APPLET --gui-run". The
 * output of the applet then shows in a window. Refer to docs/gui.md.
 *
 * This file uses only ANSI ("A") functions of kernel32.dll, so that it
 * operates on Windows 95 and later.
 */
#include <windows.h>

#ifndef NB_APPLET
#error "Set the applet name with -DNB_APPLET=\"name\""
#endif

#ifdef NB_GUI
#define SB_CREATE_FLAGS DETACHED_PROCESS
#else
#define SB_CREATE_FLAGS 0
#endif

/* Name of the main program, in the directory of the springboard. */
#define NB_MAIN_EXE "neobox.exe"

/*
 * Writes a text to standard error. The springboard does not use the C
 * library for output, so that it stays small.
 */
static void sb_error(const char *text)
{
    HANDLE h = GetStdHandle(STD_ERROR_HANDLE);
    DWORD written;

    if (h != NULL && h != INVALID_HANDLE_VALUE)
        WriteFile(h, text, (DWORD)lstrlenA(text), &written, NULL);
}

/*
 * Returns a pointer to the arguments in a command line, after the
 * program name. The program name can be in double quotes.
 */
static const char *sb_skip_program_name(const char *cmd)
{
    if (*cmd == '"') {
        cmd++;
        while (*cmd != '\0' && *cmd != '"')
            cmd++;
        if (*cmd == '"')
            cmd++;
    } else {
        while (*cmd != '\0' && *cmd != ' ' && *cmd != '\t')
            cmd++;
    }
    while (*cmd == ' ' || *cmd == '\t')
        cmd++;
    return cmd;
}

#if defined(NB_HAVE_GUI) && !defined(NB_GUI)
/*
 * Returns TRUE if the springboard has a console of its own, which no
 * other program uses, and standard output goes to this console. This
 * is true when the user starts the springboard from Explorer. It is
 * false in cmd.exe, and when the output goes to a file or a pipe.
 */
static BOOL sb_own_console(void)
{
    typedef DWORD(WINAPI * list_fn)(LPDWORD, DWORD);
    HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
    CONSOLE_SCREEN_BUFFER_INFO csbi;
    DWORD mode, ids[4];
    list_fn list;

    if (out == NULL || out == INVALID_HANDLE_VALUE || !GetConsoleMode(out, &mode))
        return FALSE;
    /* GetConsoleProcessList is on Windows XP and later. */
    list = (list_fn)(void *)GetProcAddress(GetModuleHandleA("kernel32.dll"),
                                           "GetConsoleProcessList");
    if (list != NULL)
        return list(ids, 4) == 1;
    /* On older Windows, a new console has the cursor at the top left. */
    if (!GetConsoleScreenBufferInfo(out, &csbi))
        return FALSE;
    return csbi.dwCursorPosition.X == 0 && csbi.dwCursorPosition.Y == 0;
}

/*
 * Hides the console window of the springboard, if Windows can give its
 * handle (Windows 2000 and later).
 */
static void sb_hide_console(void)
{
    typedef HWND(WINAPI * window_fn)(void);
    window_fn get = (window_fn)(void *)GetProcAddress(GetModuleHandleA("kernel32.dll"),
                                                      "GetConsoleWindow");
    HWND w = get != NULL ? get() : NULL;

    if (w != NULL)
        ShowWindow(w, SW_HIDE);
}
#endif

/*
 * Program entry. Starts neobox.exe with the applet name and the
 * arguments of the springboard. Returns the exit code of neobox.exe, or
 * 127 if the springboard cannot start it.
 */
int main(void)
{
    char path[MAX_PATH];
    char *slash;
    char *cmd;
    const char *args;
    DWORD len;
    DWORD exit_code = 127;
    STARTUPINFOA si;
    PROCESS_INFORMATION pi;

    /* Step 1: Find neobox.exe in the directory of this program. */
    len = GetModuleFileNameA(NULL, path, sizeof path);
    if (len == 0 || len >= sizeof path) {
        sb_error(NB_APPLET ": cannot find the program directory\r\n");
        return 127;
    }
    slash = path;
    for (cmd = path; *cmd != '\0'; cmd++) {
        if (*cmd == '\\' || *cmd == '/')
            slash = cmd + 1;
    }
    if ((DWORD)(slash - path) + sizeof NB_MAIN_EXE > sizeof path) {
        sb_error(NB_APPLET ": the program path is too long\r\n");
        return 127;
    }
    lstrcpyA(slash, NB_MAIN_EXE);

    /* Step 2: Make the command line "path" APPLET ARGUMENTS. */
    args = sb_skip_program_name(GetCommandLineA());
    cmd = (char *)HeapAlloc(GetProcessHeap(), 0,
                            (SIZE_T)lstrlenA(path) + (SIZE_T)lstrlenA(args) +
                                sizeof NB_APPLET + 24);
    if (cmd == NULL) {
        sb_error(NB_APPLET ": out of memory\r\n");
        return 127;
    }
    lstrcpyA(cmd, "\"");
    lstrcatA(cmd, path);
    lstrcatA(cmd, "\" " NB_APPLET);
    if (*args != '\0') {
        lstrcatA(cmd, " ");
        lstrcatA(cmd, args);
    }

#if defined(NB_HAVE_GUI) && !defined(NB_GUI)
    /*
     * Started from Explorer without arguments: open the window mode and
     * do not wait. The buffer of cmd has space for " --gui-run".
     */
    if (*args == '\0' && sb_own_console()) {
        lstrcatA(cmd, " --gui-run");
        sb_hide_console();
        ZeroMemory(&si, sizeof si);
        si.cb = sizeof si;
        ZeroMemory(&pi, sizeof pi);
        if (!CreateProcessA(path, cmd, NULL, NULL, FALSE, DETACHED_PROCESS, NULL, NULL, &si,
                            &pi)) {
            HeapFree(GetProcessHeap(), 0, cmd);
            return 127;
        }
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        HeapFree(GetProcessHeap(), 0, cmd);
        return 0;
    }
#endif

    /*
     * The springboard ignores CTRL+C. neobox.exe has the same console,
     * thus it gets CTRL+C and stops, and the springboard then returns
     * its exit code. Windows 9x does not support a NULL handler; the
     * call then fails, and this is not a problem.
     */
    SetConsoleCtrlHandler(NULL, TRUE);

    /* Step 3: Start neobox.exe and wait for it. */
    ZeroMemory(&si, sizeof si);
    si.cb = sizeof si;
    ZeroMemory(&pi, sizeof pi);
    if (!CreateProcessA(path, cmd, NULL, NULL, TRUE, SB_CREATE_FLAGS, NULL, NULL, &si,
                        &pi)) {
        sb_error(NB_APPLET ": cannot start " NB_MAIN_EXE
                           " (it must be in the same directory)\r\n");
        HeapFree(GetProcessHeap(), 0, cmd);
        return 127;
    }
    WaitForSingleObject(pi.hProcess, INFINITE);
    GetExitCodeProcess(pi.hProcess, &exit_code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    HeapFree(GetProcessHeap(), 0, cmd);
    return (int)exit_code;
}
