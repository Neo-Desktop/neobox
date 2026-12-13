/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * logonsessions.cpp - The "logonsessions" applet. Shows the logon
 * sessions of the computer.
 *
 * The functions are the same as those of LogonSessions.
 *
 * Usage: logonsessions [-p] [-c]
 *   -p  Show the processes of each session.
 *   -c  Write CSV.
 *
 * The data comes from LsaEnumerateLogonSessions and
 * LsaGetLogonSessionData (secur32.dll, Windows XP and later). The applet
 * must run as an administrator to see the sessions of other users.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbproc.h"
#include "../lib/nbsec.h"
#include "../lib/nbutil.h"

/* LSA_UNICODE_STRING. */
struct ls_ustr {
    USHORT length; /* In bytes. */
    USHORT max_length;
    WCHAR *buffer;
};

/* SECURITY_LOGON_SESSION_DATA, the fields up to UPN (Windows XP). */
struct ls_data {
    ULONG size;
    LUID luid;
    struct ls_ustr user;
    struct ls_ustr domain;
    struct ls_ustr package;
    ULONG logon_type;
    ULONG session;
    PSID sid;
    LARGE_INTEGER logon_time;
    struct ls_ustr server;
    struct ls_ustr dns_domain;
    struct ls_ustr upn;
};

typedef LONG(WINAPI *ls_enum_fn)(ULONG *, LUID **);
typedef LONG(WINAPI *ls_data_fn)(LUID *, struct ls_data **);
typedef LONG(WINAPI *ls_free_fn)(void *);

/*
 * Returns the name of a logon type (SECURITY_LOGON_TYPE).
 */
static const char *ls_type_name(ULONG t)
{
    static const char *const names[] = {
        "(none)", "(1)", "Interactive", "Network", "Batch", "Service", "Proxy", "Unlock",
        "NetworkCleartext", "NewCredentials", "RemoteInteractive", "CachedInteractive",
        "CachedRemoteInteractive", "CachedUnlock"};
    return t < sizeof names / sizeof names[0] ? names[t] : "(unknown)";
}

/*
 * Converts an LSA string into ANSI text in buf (size bytes). An empty
 * or missing string gives "".
 */
static void ls_text(const struct ls_ustr *s, char *buf, int size)
{
    if (s->buffer == NULL || s->length == 0) {
        buf[0] = '\0';
        return;
    }
    nb_wide_to_ansi(s->buffer, s->length / 2, buf, size);
}

/*
 * Writes a CSV field: in quotes, with each quote doubled.
 */
static void ls_csv(const char *text, BOOL last)
{
    putchar('"');
    for (; *text != '\0'; text++) {
        if (*text == '"')
            putchar('"');
        putchar(*text);
    }
    putchar('"');
    putchar(last ? '\n' : ',');
}

/*
 * Returns TRUE if the token of the process pid is in the logon session
 * luid. Reads TokenStatistics.AuthenticationId.
 */
static BOOL ls_proc_in(DWORD pid, const LUID *luid)
{
    HANDLE ph, th;
    BYTE stats[64]; /* TOKEN_STATISTICS: TokenId (8), AuthenticationId (8), ... */
    DWORD got = 0;
    BOOL in = FALSE;

    ph = OpenProcess(0x1000 /* PROCESS_QUERY_LIMITED_INFORMATION */, FALSE, pid);
    if (ph == NULL)
        ph = OpenProcess(PROCESS_QUERY_INFORMATION, FALSE, pid);
    if (ph == NULL)
        return FALSE;
    if (OpenProcessToken(ph, TOKEN_QUERY, &th)) {
        if (GetTokenInformation(th, TokenStatistics, stats, sizeof stats, &got) && got >= 16) {
            const LUID *auth = (const LUID *)(stats + 8);
            in = auth->LowPart == luid->LowPart && auth->HighPart == luid->HighPart;
        }
        CloseHandle(th);
    }
    CloseHandle(ph);
    return in;
}

/*
 * Writes the processes of the logon session luid. pl is a process
 * snapshot.
 */
static void ls_procs(const struct nb_proclist *pl, const LUID *luid)
{
    DWORD i;

    for (i = 0; i < pl->count; i++)
        if (ls_proc_in(pl->procs[i].pid, luid))
            printf("     %5lu: %s\n", pl->procs[i].pid, pl->procs[i].name);
}

/*
 * Writes the usage text.
 */
static void ls_usage(void)
{
    fprintf(stderr, "Usage: logonsessions [-p] [-c]\n"
                    "  -p  Show the processes of each session.\n"
                    "  -c  Write CSV.\n");
}

/*
 * Entry function of the "logonsessions" applet.
 */
int nb_applet_logonsessions(int argc, char **argv)
{
    ls_enum_fn enum_fn = (ls_enum_fn)(void *)nb_proc("secur32.dll", "LsaEnumerateLogonSessions");
    ls_data_fn data_fn = (ls_data_fn)(void *)nb_proc("secur32.dll", "LsaGetLogonSessionData");
    ls_free_fn free_fn = (ls_free_fn)(void *)nb_proc("secur32.dll", "LsaFreeReturnBuffer");
    struct nb_proclist pl;
    struct nb_getopt go;
    BOOL procs = FALSE, csv = FALSE, have_pl = FALSE;
    ULONG count = 0, i, shown = 0;
    LUID *list = NULL;
    LONG status;
    int c;

    memset(&go, 0, sizeof go);
    while ((c = nb_getopt(argc, argv, "pc", &go)) != -1) {
        switch (c) {
        case 'p': procs = TRUE; break;
        case 'c': csv = TRUE; break;
        default: ls_usage(); return 2;
        }
    }
    if (go.index < argc) {
        ls_usage();
        return 2;
    }
    if (enum_fn == NULL || data_fn == NULL || free_fn == NULL) {
        fprintf(stderr, "logonsessions: this version of Windows has no logon session functions\n");
        return 1;
    }
    nb_enable_privilege("SeDebugPrivilege");
    status = enum_fn(&count, &list);
    if (status != 0) {
        fprintf(stderr, "logonsessions: LsaEnumerateLogonSessions failed (0x%08lX)\n",
                (unsigned long)status);
        return 1;
    }
    if (procs && !csv && nb_proc_snapshot(&pl, FALSE) == 0)
        have_pl = TRUE;
    if (csv)
        printf("\"Logon session\",\"User name\",\"Auth package\",\"Logon type\",\"Session\","
               "\"SID\",\"Logon time\",\"Logon server\",\"DNS domain\",\"UPN\"\n");
    for (i = 0; i < count; i++) {
        struct ls_data *d = NULL;
        char luid[32], user[256], domain[256], name[520], pkg[64], sid[128] = "", when[32] = "";
        char server[256], dns[256], upn[256];
        if (data_fn(&list[i], &d) != 0 || d == NULL)
            continue;
        wsprintfA(luid, "%08lx:%08lx", (unsigned long)d->luid.HighPart,
                  (unsigned long)d->luid.LowPart);
        ls_text(&d->user, user, sizeof user);
        ls_text(&d->domain, domain, sizeof domain);
        ls_text(&d->package, pkg, sizeof pkg);
        ls_text(&d->server, server, sizeof server);
        ls_text(&d->dns_domain, dns, sizeof dns);
        ls_text(&d->upn, upn, sizeof upn);
        wsprintfA(name, "%s\\%s", domain, user);
        if (d->sid != NULL)
            nb_sid_to_string(d->sid, sid, sizeof sid);
        if (d->logon_time.QuadPart > 0) {
            FILETIME ft;
            ft.dwLowDateTime = d->logon_time.LowPart;
            ft.dwHighDateTime = (DWORD)d->logon_time.HighPart;
            nb_format_filetime(&ft, when);
        }
        if (csv) {
            char sess[16];
            wsprintfA(sess, "%lu", d->session);
            ls_csv(luid, FALSE);
            ls_csv(name, FALSE);
            ls_csv(pkg, FALSE);
            ls_csv(ls_type_name(d->logon_type), FALSE);
            ls_csv(sess, FALSE);
            ls_csv(sid, FALSE);
            ls_csv(when, FALSE);
            ls_csv(server, FALSE);
            ls_csv(dns, FALSE);
            ls_csv(upn, TRUE);
        } else {
            printf("[%lu] Logon session %s:\n", shown, luid);
            printf("    User name:    %s\n", name);
            printf("    Auth package: %s\n", pkg);
            printf("    Logon type:   %s\n", ls_type_name(d->logon_type));
            printf("    Session:      %lu\n", d->session);
            printf("    Sid:          %s\n", sid);
            printf("    Logon time:   %s\n", when);
            printf("    Logon server: %s\n", server);
            printf("    DNS Domain:   %s\n", dns);
            printf("    UPN:          %s\n", upn);
            if (have_pl)
                ls_procs(&pl, &d->luid);
            printf("\n");
        }
        shown++;
        free_fn(d);
    }
    free_fn(list);
    if (have_pl)
        nb_proc_free(&pl);
    return 0;
}
