/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * loggedon.cpp - The "loggedon" applet. Shows the users that are logged
 * on to a computer.
 *
 * The functions are the same as those of PsLoggedOn.
 *
 * Usage: loggedon [-l] [-x] [\\computer]
 *   -l  Show only local logons. Do not show resource share sessions.
 *   -x  Do not show logon times.
 *
 * Local logons: the applet reads the user profiles that are loaded
 * below HKEY_USERS. The logon time is the last write time of the
 * "Volatile Environment" key of the profile; this time is approximate.
 * Resource share sessions: the applet calls NetSessionEnum.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbsec.h"
#include "../lib/nbutil.h"

/* Level 10 session data of NetSessionEnum (SESSION_INFO_10). */
struct lo_session {
    WCHAR *client;
    WCHAR *user;
    DWORD active_secs;
    DWORD idle_secs;
};

typedef DWORD(WINAPI *net_session_enum_fn)(WCHAR *, WCHAR *, WCHAR *, DWORD, BYTE **,
                                           DWORD, DWORD *, DWORD *, DWORD *);
typedef DWORD(WINAPI *net_free_fn)(void *);

/*
 * Writes the users with a loaded profile below HKEY_USERS. system is
 * the remote computer, or NULL. Returns the number of users.
 */
static int lo_local(const char *system, BOOL times)
{
    HKEY users = HKEY_USERS;
    HKEY remote = NULL;
    char name[256];
    DWORD i, nlen;
    FILETIME ft;
    int count = 0;

    if (system != NULL) {
        LONG rc = RegConnectRegistryA(system, HKEY_USERS, &remote);
        if (rc != ERROR_SUCCESS) {
            nb_win_error("loggedon", "cannot connect to the remote registry", (DWORD)rc);
            return -1;
        }
        users = remote;
    }

    for (i = 0;; i++) {
        PSID sid;
        char account[512];
        char when[32];
        HKEY vol;
        char sub[300];

        nlen = sizeof name;
        if (RegEnumKeyExA(users, i, name, &nlen, NULL, NULL, NULL, &ft) != ERROR_SUCCESS)
            break;
        /* Only real user accounts: S-1-5-21-..., and not ..._Classes. */
        if (_strnicmp(name, "S-1-5-21-", 9) != 0 || strchr(name, '_') != NULL)
            continue;
        if (count == 0)
            printf("Users logged on locally:\n");
        count++;

        lstrcpyA(when, "<unknown time>");
        _snprintf(sub, sizeof sub, "%s\\Volatile Environment", name);
        sub[sizeof sub - 1] = '\0';
        if (RegOpenKeyExA(users, sub, 0, KEY_READ, &vol) == ERROR_SUCCESS) {
            FILETIME vft;
            if (RegQueryInfoKeyA(vol, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL,
                                 NULL, NULL, &vft) == ERROR_SUCCESS)
                nb_format_filetime(&vft, when);
            RegCloseKey(vol);
        }

        sid = nb_string_to_sid(name);
        if (sid == NULL || !nb_sid_to_name(system, sid, account, sizeof account))
            lstrcpynA(account, name, sizeof account);
        nb_free(sid);
        if (times)
            printf("     %-22s %s\n", when, account);
        else
            printf("     %s\n", account);
    }
    if (count == 0)
        printf("No one is logged on locally.\n");
    if (remote != NULL)
        RegCloseKey(remote);
    return count;
}

/*
 * Writes the users with a resource share session (NetSessionEnum).
 * system is the remote computer, or NULL.
 */
static void lo_shares(const char *system, BOOL times)
{
    net_session_enum_fn enum_fn =
        (net_session_enum_fn)(void *)nb_proc("netapi32.dll", "NetSessionEnum");
    net_free_fn free_fn = (net_free_fn)(void *)nb_proc("netapi32.dll", "NetApiBufferFree");
    WCHAR wsys[MAX_PATH];
    BYTE *buf = NULL;
    DWORD read = 0, total = 0, resume = 0, rc, i;

    if (enum_fn == NULL || free_fn == NULL) {
        printf("Resource share sessions are not available on this Windows.\n");
        return;
    }
    if (system != NULL)
        MultiByteToWideChar(CP_ACP, 0, system, -1, wsys, MAX_PATH);
    rc = enum_fn(system != NULL ? wsys : NULL, NULL, NULL, 10, &buf, (DWORD)-1, &read,
                 &total, &resume);
    if (rc != ERROR_SUCCESS && rc != ERROR_MORE_DATA) {
        nb_win_error("loggedon", "cannot read the resource share sessions", rc);
        return;
    }
    if (read == 0) {
        printf("No one is logged on via resource shares.\n");
    } else {
        const struct lo_session *s = (const struct lo_session *)buf;
        ULONGLONG now = nb_now();
        printf("Users logged on via resource shares:\n");
        for (i = 0; i < read; i++) {
            char user[256], client[256], when[32];
            FILETIME ft;
            ULONGLONG start = now - (ULONGLONG)s[i].active_secs * 10000000ULL;
            ft.dwLowDateTime = (DWORD)start;
            ft.dwHighDateTime = (DWORD)(start >> 32);
            nb_format_filetime(&ft, when);
            nb_wide_to_ansi(s[i].user, s[i].user ? lstrlenW(s[i].user) : 0, user,
                            sizeof user);
            nb_wide_to_ansi(s[i].client, s[i].client ? lstrlenW(s[i].client) : 0,
                            client, sizeof client);
            if (times)
                printf("     %-22s %s (from %s)\n", when, user, client);
            else
                printf("     %s (from %s)\n", user, client);
        }
    }
    free_fn(buf);
}

/*
 * Entry function of the "loggedon" applet.
 */
int nb_applet_loggedon(int argc, char **argv)
{
    struct nb_getopt g;
    BOOL local_only = FALSE, times = TRUE;
    const char *system = NULL;
    char computer[MAX_COMPUTERNAME_LENGTH + 1];
    DWORD len = sizeof computer;
    int c;

    memset(&g, 0, sizeof g);
    while ((c = nb_getopt(argc, argv, "lxh?", &g)) != -1) {
        switch (c) {
        case 'l': local_only = TRUE; break;
        case 'x': times = FALSE; break;
        default:
            fprintf(stderr, "Usage: loggedon [-l] [-x] [\\\\computer]\n"
                            "  -l  Show only local logons.\n"
                            "  -x  Do not show logon times.\n");
            return c == 'h' ? 0 : 1;
        }
    }
    if (g.index < argc) {
        if (argv[g.index][0] != '\\' || argv[g.index][1] != '\\') {
            fprintf(stderr, "loggedon: searching for a user is not supported yet\n");
            return 1;
        }
        system = argv[g.index];
    }
    if (system == NULL && !GetComputerNameA(computer, &len))
        lstrcpyA(computer, "this computer");

    printf("Logon information for %s%s:\n\n", system != NULL ? "" : "\\\\",
           system != NULL ? system : computer);
    if (lo_local(system, times) < 0)
        return 1;
    if (!local_only) {
        printf("\n");
        lo_shares(system, times);
    }
    return 0;
}
