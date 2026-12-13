/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * getsid.cpp - The "getsid" applet. Shows the SID of a computer or an
 * account, or the account of a SID.
 *
 * The functions are the same as those of PsGetSid.
 *
 * Usage: getsid [\\computer] [account | SID] ...
 *   Without an account, the applet shows the SID of the computer.
 *   With an account name, the applet shows its SID.
 *   With a SID (S-1-...), the applet shows its account name.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbsec.h"
#include "../lib/nbutil.h"

/*
 * Writes the SID of an account name. Returns TRUE if correct.
 */
static BOOL getsid_name(const char *system, const char *name)
{
    char domain[256];
    char text[256];
    PSID sid = nb_name_to_sid(system, name, domain, sizeof domain);

    if (sid == NULL || !nb_sid_to_string(sid, text, sizeof text)) {
        char what[300];
        _snprintf(what, sizeof what, "cannot find the SID of %s", name);
        what[sizeof what - 1] = '\0';
        nb_win_error("getsid", what, GetLastError());
        nb_free(sid);
        return FALSE;
    }
    if (strchr(name, '\\') == NULL && domain[0] != '\0')
        printf("SID for %s\\%s:\n%s\n\n", domain, name, text);
    else
        printf("SID for %s:\n%s\n\n", name, text);
    nb_free(sid);
    return TRUE;
}

/*
 * Writes the account name of SID text. Returns TRUE if correct.
 */
static BOOL getsid_sid(const char *system, const char *text)
{
    char name[512];
    PSID sid = nb_string_to_sid(text);

    if (sid == NULL) {
        fprintf(stderr, "getsid: %s is not a correct SID\n", text);
        return FALSE;
    }
    if (!nb_sid_to_name(system, sid, name, sizeof name)) {
        char what[300];
        _snprintf(what, sizeof what, "cannot find the account of %s", text);
        what[sizeof what - 1] = '\0';
        nb_win_error("getsid", what, GetLastError());
        nb_free(sid);
        return FALSE;
    }
    printf("Account for %s:\n%s\n\n", text, name);
    nb_free(sid);
    return TRUE;
}

/*
 * Entry function of the "getsid" applet. Returns 0 if all lookups were
 * correct, else 1.
 */
int nb_applet_getsid(int argc, char **argv)
{
    struct nb_getopt g;
    const char *system = NULL;
    char computer[MAX_COMPUTERNAME_LENGTH + 1];
    DWORD len = sizeof computer;
    int failures = 0;
    int c, a;

    memset(&g, 0, sizeof g);
    while ((c = nb_getopt(argc, argv, "h?", &g)) != -1) {
        fprintf(stderr, "Usage: getsid [\\\\computer] [account | SID] ...\n");
        return c == 'h' ? 0 : 1;
    }
    a = g.index;
    if (a < argc && argv[a][0] == '\\' && argv[a][1] == '\\') {
        system = argv[a];
        a++;
    }

    if (a >= argc) {
        /* The SID of a computer is the SID of its own name. */
        char text[256];
        const char *name = system != NULL ? system + 2 : computer;
        PSID sid;

        if (system == NULL && !GetComputerNameA(computer, &len)) {
            nb_win_error("getsid", "cannot get the computer name", GetLastError());
            return 1;
        }
        sid = nb_name_to_sid(system, name, NULL, 0);
        if (sid == NULL || !nb_sid_to_string(sid, text, sizeof text)) {
            nb_win_error("getsid", "cannot find the computer SID", GetLastError());
            nb_free(sid);
            return 1;
        }
        printf("SID for \\\\%s:\n%s\n\n", name, text);
        nb_free(sid);
        return 0;
    }

    for (; a < argc; a++) {
        BOOL ok = (_strnicmp(argv[a], "S-1-", 4) == 0) ? getsid_sid(system, argv[a])
                                                         : getsid_name(system, argv[a]);
        if (!ok)
            failures++;
    }
    return failures == 0 ? 0 : 1;
}
