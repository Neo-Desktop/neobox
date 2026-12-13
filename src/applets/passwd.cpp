/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * passwd.cpp - The "passwd" applet. Changes the password of an account.
 *
 * The functions are the same as those of PsPasswd.
 *
 * Usage: passwd [\\computer] [-o oldpassword] user [newpassword]
 *   \\computer   Change the account on this computer or domain
 *                controller. The default is this computer.
 *   -o password  The old password. With -o, the user changes the own
 *                password (NetUserChangePassword). Without -o, an
 *                administrator sets a new password (NetUserSetInfo).
 *   newpassword  If it is not given, the applet asks for it two times
 *                and does not show what you type.
 *
 * A password on the command line can stay in the command history and in
 * process lists. Let the applet ask for it if possible.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbutil.h"

#define PW_MAX 256

typedef DWORD(WINAPI *pw_change_fn)(LPCWSTR, LPCWSTR, LPCWSTR, LPCWSTR);
typedef DWORD(WINAPI *pw_set_fn)(LPCWSTR, LPCWSTR, DWORD, LPBYTE, LPDWORD);

/*
 * Writes the usage text to standard error.
 */
static void pw_usage(void)
{
    fprintf(stderr, "Usage: passwd [\\\\computer] [-o oldpassword] user [newpassword]\n"
                    "  -o  The old password: change your own password.\n");
}

/*
 * Returns TRUE if the two UTF-16 strings are the same. Windows 9x has
 * lstrcmpW only as a stub, so the applet compares the characters.
 */
static BOOL pw_same(const WCHAR *a, const WCHAR *b)
{
    while (*a != 0 && *a == *b) {
        a++;
        b++;
    }
    return *a == *b;
}

/*
 * Reads one line from the console without echo, after the prompt.
 * Writes it as UTF-16 into out (PW_MAX characters). Returns FALSE if
 * there is no input.
 */
static BOOL pw_read_hidden(const char *prompt, WCHAR *out)
{
    HANDLE in = GetStdHandle(STD_INPUT_HANDLE);
    char line[PW_MAX];
    DWORD mode = 0, got = 0;
    BOOL console = GetConsoleMode(in, &mode);
    BOOL ok;

    fputs(prompt, stderr);
    fflush(stderr);
    if (console)
        SetConsoleMode(in, mode & ~(DWORD)ENABLE_ECHO_INPUT);
    ok = ReadFile(in, line, sizeof line - 1, &got, NULL) && got > 0;
    if (console) {
        SetConsoleMode(in, mode);
        fputs("\n", stderr);
    }
    if (!ok)
        return FALSE;
    line[got] = '\0';
    line[strcspn(line, "\r\n")] = '\0';
    MultiByteToWideChar(CP_ACP, 0, line, -1, out, PW_MAX);
    SecureZeroMemory(line, sizeof line);
    return TRUE;
}

/*
 * Asks for level 0 data of an account, to find out if it exists.
 * Returns 0 if it exists or if the system cannot tell, else the error
 * code (for example NERR_UserNotFound).
 */
static DWORD pw_check_user(const WCHAR *server, const WCHAR *user)
{
    typedef DWORD(WINAPI * get_fn)(LPCWSTR, LPCWSTR, DWORD, LPBYTE *);
    typedef DWORD(WINAPI * free_fn)(LPVOID);
    get_fn get = (get_fn)(void *)nb_proc("netapi32.dll", "NetUserGetInfo");
    free_fn fre = (free_fn)(void *)nb_proc("netapi32.dll", "NetApiBufferFree");
    LPBYTE buf = NULL;
    DWORD rc;

    if (get == NULL || fre == NULL)
        return 0;
    rc = get(server, user, 0, &buf);
    if (buf != NULL)
        fre(buf);
    return rc;
}

/*
 * Entry function of the "passwd" applet.
 */
int nb_applet_passwd(int argc, char **argv)
{
    pw_change_fn change =
        (pw_change_fn)(void *)nb_proc("netapi32.dll", "NetUserChangePassword");
    pw_set_fn set = (pw_set_fn)(void *)nb_proc("netapi32.dll", "NetUserSetInfo");
    WCHAR wserver[MAX_PATH], wuser[PW_MAX], wold[PW_MAX], wnew[PW_MAX], again[PW_MAX];
    const char *server = NULL, *old = NULL;
    struct nb_getopt st;
    DWORD rc, parm = 0;
    int c, nargs;

    memset(&st, 0, sizeof st);
    if (argc > 1 && argv[1][0] == '\\' && argv[1][1] == '\\') {
        server = argv[1];
        st.index = 2;
    }
    while ((c = nb_getopt(argc, argv, "o:", &st)) != -1) {
        switch (c) {
        case 'o': old = st.arg; break;
        default:
            pw_usage();
            return 2;
        }
    }
    nargs = argc - st.index;
    if (nargs < 1 || nargs > 2) {
        pw_usage();
        return 2;
    }
    if (change == NULL || set == NULL) {
        fprintf(stderr, "passwd: this Windows does not have the NetUser functions\n");
        return 1;
    }
    if (server != NULL)
        MultiByteToWideChar(CP_ACP, 0, server, -1, wserver, MAX_PATH);
    MultiByteToWideChar(CP_ACP, 0, argv[st.index], -1, wuser, PW_MAX);
    /* Make sure that the account exists before the applet asks for a
     * password. */
    rc = pw_check_user(server ? wserver : NULL, wuser);
    if (rc != 0) {
        nb_win_error("passwd", "cannot find the account", rc);
        return 1;
    }
    if (nargs == 2) {
        MultiByteToWideChar(CP_ACP, 0, argv[st.index + 1], -1, wnew, PW_MAX);
    } else {
        if (!pw_read_hidden("New password: ", wnew) ||
            !pw_read_hidden("Type the new password again: ", again)) {
            fprintf(stderr, "passwd: no password was given\n");
            return 1;
        }
        if (!pw_same(wnew, again)) {
            SecureZeroMemory(wnew, sizeof wnew);
            SecureZeroMemory(again, sizeof again);
            fprintf(stderr, "passwd: the two passwords are not the same\n");
            return 1;
        }
        SecureZeroMemory(again, sizeof again);
    }
    if (old != NULL) {
        MultiByteToWideChar(CP_ACP, 0, old, -1, wold, PW_MAX);
        rc = change(server ? wserver : NULL, wuser, wold, wnew);
        SecureZeroMemory(wold, sizeof wold);
    } else {
        /* USER_INFO_1003: one pointer to the new password. */
        WCHAR *info = wnew;
        rc = set(server ? wserver : NULL, wuser, 1003, (LPBYTE)&info, &parm);
    }
    SecureZeroMemory(wnew, sizeof wnew);
    if (rc != 0) {
        nb_win_error("passwd", "cannot change the password", rc);
        return 1;
    }
    printf("The password of %s is changed.\n", argv[st.index]);
    return 0;
}
