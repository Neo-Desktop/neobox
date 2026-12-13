/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * exec.cpp - The "exec" applet. Runs a program as another user, as
 * SYSTEM, elevated or with limited rights, on this computer.
 *
 * The functions are those of PsExec for this computer. Remote
 * computers are not supported yet.
 *
 * Usage: exec [options] program [arguments]
 *   -u user      Run as this user ("user", "DOMAIN\user" or
 *                "user@domain"). Needs Windows 2000 or later.
 *   -p password  The password of -u. Without -p, the applet asks.
 *   -s           Run as the SYSTEM account. Needs Windows Vista or
 *                later and administrator rights.
 *   -h           Run elevated (UAC prompt). Needs Windows Vista or later.
 *   -l           Run with limited rights: no administrator group and
 *                no privileges. Needs Windows 2000 or later.
 *   -d           Do not wait for the program to stop.
 *   -w dir       The working directory of the program.
 *   -low, -belownormal, -abovenormal, -high, -realtime
 *                The priority class of the program.
 *
 * Without -d, the applet waits for the program and returns its exit
 * code. The program uses the same console as the applet.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbproc.h"
#include "../lib/nbutil.h"

#define EX_MAX_CMD 8192
#ifndef BELOW_NORMAL_PRIORITY_CLASS
#define BELOW_NORMAL_PRIORITY_CLASS 0x00004000
#endif
#ifndef ABOVE_NORMAL_PRIORITY_CLASS
#define ABOVE_NORMAL_PRIORITY_CLASS 0x00008000
#endif
#define EX_LOGON_WITH_PROFILE 1
#define EX_DISABLE_MAX_PRIVILEGE 1

/* Options of the applet. */
struct ex_opts {
    const char *user;       /* -u */
    const char *password;   /* -p */
    BOOL system;            /* -s */
    BOOL elevated;          /* -h */
    BOOL limited;           /* -l */
    BOOL detach;            /* -d */
    const char *dir;        /* -w */
    DWORD priority;         /* Priority class, or 0. */
};

/* Layout of SHELLEXECUTEINFOA. */
struct ex_sei {
    DWORD cbSize;
    ULONG fMask;
    HWND hwnd;
    LPCSTR lpVerb, lpFile, lpParameters, lpDirectory;
    int nShow;
    HINSTANCE hInstApp;
    void *lpIDList;
    LPCSTR lpClass;
    HKEY hkeyClass;
    DWORD dwHotKey;
    HANDLE hIcon;
    HANDLE hProcess;
};

/*
 * Writes the usage text to standard error.
 */
static void ex_usage(void)
{
    fprintf(stderr,
            "Usage: exec [options] program [arguments]\n"
            "  -u user      Run as this user.\n"
            "  -p password  The password of -u (the applet asks if it is not given).\n"
            "  -s           Run as SYSTEM (Vista and later, administrator).\n"
            "  -h           Run elevated (Vista and later).\n"
            "  -l           Run with limited rights.\n"
            "  -d           Do not wait for the program.\n"
            "  -w dir       Working directory.\n"
            "  -low | -belownormal | -abovenormal | -high | -realtime\n");
}

/*
 * Returns the priority class of a priority option, or 0 if the
 * option is not a priority option.
 */
static DWORD ex_priority(const char *opt)
{
    if (_stricmp(opt, "low") == 0)
        return IDLE_PRIORITY_CLASS;
    if (_stricmp(opt, "belownormal") == 0)
        return BELOW_NORMAL_PRIORITY_CLASS;
    if (_stricmp(opt, "abovenormal") == 0)
        return ABOVE_NORMAL_PRIORITY_CLASS;
    if (_stricmp(opt, "high") == 0)
        return HIGH_PRIORITY_CLASS;
    if (_stricmp(opt, "realtime") == 0)
        return REALTIME_PRIORITY_CLASS;
    return 0;
}

/*
 * Appends one argument to the command line cmd (EX_MAX_CMD bytes), in
 * quotes if it has a space, a tab or a quote. Returns FALSE if the
 * command line is too long.
 */
static BOOL ex_append_arg(char *cmd, const char *arg)
{
    size_t len = strlen(cmd);
    BOOL quote = arg[0] == '\0' || strpbrk(arg, " \t\"") != NULL;
    const char *p;
    size_t slashes = 0;

    if (len + strlen(arg) * 2 + 4 >= EX_MAX_CMD)
        return FALSE;
    if (len > 0)
        cmd[len++] = ' ';
    if (!quote) {
        strcpy(cmd + len, arg);
        return TRUE;
    }
    /* The rules of CommandLineToArgvW: double the backslashes before a
     * quote, and escape the quote. */
    cmd[len++] = '"';
    for (p = arg; *p != '\0'; p++) {
        if (*p == '\\') {
            slashes++;
        } else if (*p == '"') {
            while (slashes-- > 0)
                cmd[len++] = '\\';
            cmd[len++] = '\\';
            slashes = 0;
        } else {
            slashes = 0;
        }
        cmd[len++] = *p;
    }
    while (slashes-- > 0)
        cmd[len++] = '\\';
    cmd[len++] = '"';
    cmd[len] = '\0';
    return TRUE;
}

/*
 * Waits for the process (unless -d), writes the result and closes the
 * handles. Returns the exit code of the applet.
 */
static int ex_finish(const struct ex_opts *o, HANDLE process, HANDLE thread, DWORD pid)
{
    DWORD code = 0;

    if (thread != NULL)
        CloseHandle(thread);
    if (o->detach || process == NULL) {
        printf("Started the program with process ID %lu.\n", (unsigned long)pid);
        if (process != NULL)
            CloseHandle(process);
        return 0;
    }
    WaitForSingleObject(process, INFINITE);
    GetExitCodeProcess(process, &code);
    CloseHandle(process);
    return (int)code;
}

/*
 * Finds a process that runs as SYSTEM in the session of this process
 * (winlogon.exe) or in session 0 (services.exe, lsass.exe), and returns
 * a primary token that is a copy of its token. Returns NULL on error.
 */
static HANDLE ex_system_token(void)
{
    static const char *const names[] = {"winlogon.exe", "lsass.exe", "services.exe"};
    struct nb_proclist pl;
    HANDLE token = NULL;
    size_t n;
    DWORD i;

    memset(&pl, 0, sizeof pl);
    if (nb_proc_snapshot(&pl, FALSE) != 0)
        return NULL;
    for (n = 0; n < sizeof names / sizeof names[0] && token == NULL; n++) {
        for (i = 0; i < pl.count && token == NULL; i++) {
            HANDLE proc, tok;
            if (!nb_proc_match(&pl.procs[i], names[n], TRUE))
                continue;
            proc = OpenProcess(PROCESS_QUERY_INFORMATION, FALSE, pl.procs[i].pid);
            if (proc == NULL)
                continue;
            if (OpenProcessToken(proc, TOKEN_DUPLICATE | TOKEN_QUERY, &tok)) {
                if (!DuplicateTokenEx(tok, MAXIMUM_ALLOWED, NULL, SecurityImpersonation,
                                      TokenPrimary, &token))
                    token = NULL;
                CloseHandle(tok);
            }
            CloseHandle(proc);
        }
    }
    nb_proc_free(&pl);
    return token;
}

/*
 * Converts ANSI text to a new UTF-16 string. The caller releases it
 * with nb_free(). Returns NULL if text is NULL.
 */
static WCHAR *ex_wide(const char *text)
{
    int n;
    WCHAR *w;

    if (text == NULL)
        return NULL;
    n = MultiByteToWideChar(CP_ACP, 0, text, -1, NULL, 0);
    w = (WCHAR *)nb_alloc((size_t)(n + 1) * sizeof(WCHAR));
    if (w != NULL)
        MultiByteToWideChar(CP_ACP, 0, text, -1, w, n + 1);
    return w;
}

/*
 * Reads a password from the console without echo into buf (size
 * bytes). Returns FALSE if there is no input.
 */
static BOOL ex_read_password(char *buf, DWORD size)
{
    HANDLE in = GetStdHandle(STD_INPUT_HANDLE);
    DWORD mode = 0, got = 0;
    BOOL console = GetConsoleMode(in, &mode);
    BOOL ok;

    fputs("Password: ", stderr);
    fflush(stderr);
    if (console)
        SetConsoleMode(in, mode & ~(DWORD)ENABLE_ECHO_INPUT);
    ok = ReadFile(in, buf, size - 1, &got, NULL) && got > 0;
    if (console) {
        SetConsoleMode(in, mode);
        fputs("\n", stderr);
    }
    if (!ok)
        return FALSE;
    buf[got] = '\0';
    buf[strcspn(buf, "\r\n")] = '\0';
    return TRUE;
}

/*
 * Runs the command with CreateProcessWithLogonW (-u) or
 * CreateProcessWithTokenW (-s). Returns the exit code of the applet.
 */
static int ex_run_wide(const struct ex_opts *o, const char *cmd, HANDLE token)
{
    typedef BOOL(WINAPI * logon_fn)(LPCWSTR, LPCWSTR, LPCWSTR, DWORD, LPCWSTR, LPWSTR,
                                    DWORD, LPVOID, LPCWSTR, LPSTARTUPINFOW,
                                    LPPROCESS_INFORMATION);
    typedef BOOL(WINAPI * token_fn)(HANDLE, DWORD, LPCWSTR, LPWSTR, DWORD, LPVOID, LPCWSTR,
                                    LPSTARTUPINFOW, LPPROCESS_INFORMATION);
    WCHAR *wcmd = ex_wide(cmd), *wdir = ex_wide(o->dir);
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    DWORD flags = o->priority;
    BOOL ok = FALSE;

    memset(&si, 0, sizeof si);
    si.cb = sizeof si;
    memset(&pi, 0, sizeof pi);
    if (token != NULL) {
        token_fn with_token =
            (token_fn)(void *)nb_proc("advapi32.dll", "CreateProcessWithTokenW");
        if (with_token == NULL) {
            fprintf(stderr, "exec: -s needs Windows Vista or later\n");
        } else {
            ok = with_token(token, 0, NULL, wcmd, flags, NULL, wdir, &si, &pi);
            if (!ok)
                nb_win_error("exec", "cannot start the program as SYSTEM", GetLastError());
        }
    } else {
        logon_fn with_logon =
            (logon_fn)(void *)nb_proc("advapi32.dll", "CreateProcessWithLogonW");
        char user[256], password[256], dom[256];
        char *at;
        WCHAR *wuser, *wdomain, *wpass;

        if (with_logon == NULL) {
            fprintf(stderr, "exec: -u needs Windows 2000 or later\n");
            nb_free(wcmd);
            nb_free(wdir);
            return 1;
        }
        lstrcpynA(user, o->user, sizeof user);
        dom[0] = '\0';
        if (o->password != NULL)
            lstrcpynA(password, o->password, sizeof password);
        else if (!ex_read_password(password, sizeof password))
            password[0] = '\0';
        /* "DOMAIN\user": split. "user@domain" stays as one name. */
        at = strchr(user, '\\');
        if (at != NULL) {
            *at = '\0';
            lstrcpynA(dom, user, sizeof dom);
            memmove(user, at + 1, strlen(at + 1) + 1);
        }
        {
            wuser = ex_wide(user);
            wdomain = dom[0] ? ex_wide(dom) : (strchr(user, '@') ? NULL : ex_wide("."));
            wpass = ex_wide(password);
            SecureZeroMemory(password, sizeof password);
            ok = with_logon(wuser, wdomain, wpass, EX_LOGON_WITH_PROFILE, NULL, wcmd, flags,
                            NULL, wdir, &si, &pi);
            if (!ok)
                nb_win_error("exec", "cannot start the program as that user", GetLastError());
            if (wpass != NULL) {
                SecureZeroMemory(wpass, (size_t)lstrlenW(wpass) * sizeof(WCHAR));
                nb_free(wpass);
            }
            nb_free(wuser);
            nb_free(wdomain);
        }
    }
    nb_free(wcmd);
    nb_free(wdir);
    if (!ok)
        return 1;
    return ex_finish(o, pi.hProcess, pi.hThread, pi.dwProcessId);
}

/*
 * Runs the program elevated with ShellExecuteEx and the "runas" verb.
 * Returns the exit code of the applet.
 */
static int ex_run_elevated(const struct ex_opts *o, const char *program, const char *params)
{
    typedef BOOL(WINAPI * shex_fn)(struct ex_sei *);
    shex_fn shex = (shex_fn)(void *)nb_proc("shell32.dll", "ShellExecuteExA");
    struct ex_sei sei;

    if (shex == NULL || !nb_nt_at_least(6, 0)) {
        fprintf(stderr, "exec: -h needs Windows Vista or later\n");
        return 1;
    }
    memset(&sei, 0, sizeof sei);
    sei.cbSize = sizeof sei;
    sei.fMask = 0x00000040 /* SEE_MASK_NOCLOSEPROCESS */ | 0x00000400 /* NOASYNC */;
    sei.lpVerb = "runas";
    sei.lpFile = program;
    sei.lpParameters = params[0] ? params : NULL;
    sei.lpDirectory = o->dir;
    sei.nShow = SW_SHOWNORMAL;
    if (!shex(&sei)) {
        nb_win_error("exec", "cannot start the program elevated", GetLastError());
        return 1;
    }
    if (sei.hProcess != NULL && o->priority != 0)
        SetPriorityClass(sei.hProcess, o->priority);
    {
        typedef DWORD(WINAPI * pid_fn)(HANDLE);
        pid_fn get_pid = (pid_fn)(void *)nb_proc("kernel32.dll", "GetProcessId");
        DWORD pid = sei.hProcess != NULL && get_pid != NULL ? get_pid(sei.hProcess) : 0;
        return ex_finish(o, sei.hProcess, NULL, pid);
    }
}

/*
 * Runs the program with a restricted copy of the token of this process:
 * the administrators group is "deny only" and all privileges are
 * removed. Returns the exit code of the applet.
 */
static int ex_run_limited(const struct ex_opts *o, char *cmd)
{
    typedef BOOL(WINAPI * restrict_fn)(HANDLE, DWORD, DWORD, PSID_AND_ATTRIBUTES, DWORD,
                                       PLUID_AND_ATTRIBUTES, DWORD, PSID_AND_ATTRIBUTES,
                                       PHANDLE);
    typedef BOOL(WINAPI * as_user_fn)(HANDLE, LPCSTR, LPSTR, LPSECURITY_ATTRIBUTES,
                                      LPSECURITY_ATTRIBUTES, BOOL, DWORD, LPVOID, LPCSTR,
                                      LPSTARTUPINFOA, LPPROCESS_INFORMATION);
    restrict_fn restrict_token =
        (restrict_fn)(void *)nb_proc("advapi32.dll", "CreateRestrictedToken");
    as_user_fn as_user = (as_user_fn)(void *)nb_proc("advapi32.dll", "CreateProcessAsUserA");
    SID_IDENTIFIER_AUTHORITY nt = SECURITY_NT_AUTHORITY;
    SID_AND_ATTRIBUTES deny;
    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    HANDLE token = NULL, limited = NULL;
    PSID admins = NULL;
    BOOL ok;

    if (restrict_token == NULL || as_user == NULL) {
        fprintf(stderr, "exec: -l needs Windows 2000 or later\n");
        return 1;
    }
    if (!OpenProcessToken(GetCurrentProcess(),
                          TOKEN_DUPLICATE | TOKEN_ASSIGN_PRIMARY | TOKEN_QUERY, &token)) {
        nb_win_error("exec", "cannot open the token", GetLastError());
        return 1;
    }
    AllocateAndInitializeSid(&nt, 2, SECURITY_BUILTIN_DOMAIN_RID, DOMAIN_ALIAS_RID_ADMINS, 0,
                             0, 0, 0, 0, 0, &admins);
    deny.Sid = admins;
    deny.Attributes = 0;
    ok = restrict_token(token, EX_DISABLE_MAX_PRIVILEGE, admins ? 1 : 0, &deny, 0, NULL, 0,
                        NULL, &limited);
    CloseHandle(token);
    if (admins != NULL)
        FreeSid(admins);
    if (!ok) {
        nb_win_error("exec", "cannot make a limited token", GetLastError());
        return 1;
    }
    memset(&si, 0, sizeof si);
    si.cb = sizeof si;
    memset(&pi, 0, sizeof pi);
    ok = as_user(limited, NULL, cmd, NULL, NULL, FALSE, o->priority, NULL, o->dir, &si, &pi);
    CloseHandle(limited);
    if (!ok) {
        nb_win_error("exec", "cannot start the program", GetLastError());
        return 1;
    }
    return ex_finish(o, pi.hProcess, pi.hThread, pi.dwProcessId);
}

/*
 * Entry function of the "exec" applet.
 */
int nb_applet_exec(int argc, char **argv)
{
    static char cmd[EX_MAX_CMD], params[EX_MAX_CMD];
    struct ex_opts o;
    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    int i, modes;

    memset(&o, 0, sizeof o);
    for (i = 1; i < argc && (argv[i][0] == '-' || argv[i][0] == '/'); i++) {
        const char *opt = argv[i] + 1;
        DWORD pri = ex_priority(opt);
        if (pri != 0) {
            o.priority = pri;
        } else if (_stricmp(opt, "accepteula") == 0 || _stricmp(opt, "nobanner") == 0) {
            continue;
        } else if (_stricmp(opt, "s") == 0) {
            o.system = TRUE;
        } else if (_stricmp(opt, "h") == 0) {
            o.elevated = TRUE;
        } else if (_stricmp(opt, "l") == 0) {
            o.limited = TRUE;
        } else if (_stricmp(opt, "d") == 0) {
            o.detach = TRUE;
        } else if ((_stricmp(opt, "u") == 0 || _stricmp(opt, "p") == 0 ||
                    _stricmp(opt, "w") == 0) &&
                   i + 1 < argc) {
            const char *val = argv[++i];
            if (_stricmp(opt, "u") == 0)
                o.user = val;
            else if (_stricmp(opt, "p") == 0)
                o.password = val;
            else
                o.dir = val;
        } else {
            ex_usage();
            return 2;
        }
    }
    if (i < argc && argv[i][0] == '\\' && argv[i][1] == '\\') {
        fprintf(stderr, "exec: remote computers are not supported yet\n");
        return 1;
    }
    if (i >= argc) {
        ex_usage();
        return 2;
    }
    modes = (o.user != NULL) + o.system + o.elevated + o.limited;
    if (modes > 1) {
        fprintf(stderr, "exec: use only one of -u, -s, -h and -l\n");
        return 2;
    }
    cmd[0] = params[0] = '\0';
    if (!ex_append_arg(cmd, argv[i])) {
        fprintf(stderr, "exec: the command line is too long\n");
        return 2;
    }
    for (int k = i + 1; k < argc; k++)
        if (!ex_append_arg(cmd, argv[k]) || !ex_append_arg(params, argv[k])) {
            fprintf(stderr, "exec: the command line is too long\n");
            return 2;
        }

    if (o.elevated)
        return ex_run_elevated(&o, argv[i], params);
    if (o.limited)
        return ex_run_limited(&o, cmd);
    if (o.user != NULL)
        return ex_run_wide(&o, cmd, NULL);
    if (o.system) {
        HANDLE token;
        int rc;
        nb_enable_privilege("SeDebugPrivilege");
        token = ex_system_token();
        if (token == NULL) {
            nb_win_error("exec", "cannot get a SYSTEM token (run as administrator)",
                         GetLastError());
            return 1;
        }
        rc = ex_run_wide(&o, cmd, token);
        CloseHandle(token);
        return rc;
    }
    memset(&si, 0, sizeof si);
    si.cb = sizeof si;
    memset(&pi, 0, sizeof pi);
    if (!CreateProcessA(NULL, cmd, NULL, NULL, TRUE, o.priority, NULL, o.dir, &si, &pi)) {
        nb_win_error("exec", argv[i], GetLastError());
        return 1;
    }
    return ex_finish(&o, pi.hProcess, pi.hThread, pi.dwProcessId);
}
