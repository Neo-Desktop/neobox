/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * shares.cpp - The "shares" applet. Shows the network shares of a
 * computer.
 *
 * The functions are the same as those of NetShareView and the share
 * list of ShareEnum.
 *
 * Usage: shares [\\computer] [-c]
 *   \\computer  Ask this server. The default is this computer.
 *   -c          Write CSV.
 *
 * The applet uses NetShareEnum (netapi32.dll, NT family). For the
 * folder path and the connection count, the applet must run as an
 * administrator; other users see the names and the remarks only.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbutil.h"

/* SHARE_INFO_2. */
struct sh_info2 {
    WCHAR *name;
    DWORD type;
    WCHAR *remark;
    DWORD permissions;
    DWORD max_uses;
    DWORD current_uses;
    WCHAR *path;
    WCHAR *password;
};

/* SHARE_INFO_1. */
struct sh_info1 {
    WCHAR *name;
    DWORD type;
    WCHAR *remark;
};

typedef DWORD(WINAPI *sh_enum_fn)(WCHAR *, DWORD, BYTE **, DWORD, DWORD *, DWORD *, DWORD *);
typedef DWORD(WINAPI *sh_free_fn)(void *);

/*
 * Writes the name of a share type (STYPE_*) into buf and returns buf.
 * The "special" flag (0x80000000) marks the administrative shares, for
 * example "C$".
 */
static const char *sh_type(DWORD t, char *buf)
{
    static const char *const names[] = {"Disk", "Printer", "Device", "IPC"};
    const char *base = (t & 0xFF) < 4 ? names[t & 0xFF] : "Other";

    wsprintfA(buf, "%s%s%s", base, (t & 0x80000000UL) != 0 ? ", special" : "",
              (t & 0x40000000UL) != 0 ? ", temporary" : "");
    return buf;
}

/*
 * Converts a wide string to ANSI in buf (size bytes). NULL gives "".
 */
static const char *sh_text(const WCHAR *w, char *buf, int size)
{
    buf[0] = '\0';
    if (w != NULL)
        nb_wide_to_ansi(w, lstrlenW(w), buf, size);
    return buf;
}

/*
 * Writes a CSV field: in quotes, with each quote doubled.
 */
static void sh_csv(const char *text, BOOL last)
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
 * Entry function of the "shares" applet.
 */
int nb_applet_shares(int argc, char **argv)
{
    sh_enum_fn enm = (sh_enum_fn)(void *)nb_proc("netapi32.dll", "NetShareEnum");
    sh_free_fn fre = (sh_free_fn)(void *)nb_proc("netapi32.dll", "NetApiBufferFree");
    const char *server = NULL;
    WCHAR wserver[MAX_PATH];
    BYTE *buf = NULL;
    DWORD level = 2, count = 0, total = 0, resume = 0, rc, i;
    BOOL csv = FALSE;
    int a;

    for (a = 1; a < argc; a++) {
        if (argv[a][0] == '\\' && argv[a][1] == '\\' && server == NULL)
            server = argv[a];
        else if ((argv[a][0] == '-' || argv[a][0] == '/') && (argv[a][1] | 0x20) == 'c' &&
                 argv[a][2] == '\0')
            csv = TRUE;
        else {
            fprintf(stderr, "Usage: shares [\\\\computer] [-c]\n"
                            "  \\\\computer  Ask this server. The default is this computer.\n"
                            "  -c          Write CSV.\n");
            return 2;
        }
    }
    if (enm == NULL || fre == NULL || nb_is_win9x()) {
        fprintf(stderr, "shares: this version of Windows has no NetShareEnum\n");
        return 1;
    }
    if (server != NULL)
        MultiByteToWideChar(CP_ACP, 0, server, -1, wserver, MAX_PATH);
    rc = enm(server != NULL ? wserver : NULL, level, &buf, 0xFFFFFFFFUL, &count, &total,
             &resume);
    if (rc == ERROR_ACCESS_DENIED) {
        level = 1;
        rc = enm(server != NULL ? wserver : NULL, level, &buf, 0xFFFFFFFFUL, &count, &total,
                 &resume);
    }
    if (rc != ERROR_SUCCESS && rc != ERROR_MORE_DATA) {
        nb_win_error("shares", "NetShareEnum", rc);
        return 1;
    }
    if (csv)
        printf("\"Name\",\"Type\",\"Path\",\"Remark\",\"Connections\",\"Maximum\"\n");
    else
        printf("Shares on %s:\n\n%-20s %-22s %-36s %s\n", server != NULL ? server : "this computer",
               "Name", "Type", "Path", "Remark");
    for (i = 0; i < count; i++) {
        char name[256], remark[256], path[MAX_PATH] = "", type[48], uses[16] = "",
                                                         maxu[16] = "";
        if (level == 2) {
            const struct sh_info2 *s = (const struct sh_info2 *)buf + i;
            sh_text(s->name, name, sizeof name);
            sh_text(s->remark, remark, sizeof remark);
            sh_text(s->path, path, sizeof path);
            sh_type(s->type, type);
            wsprintfA(uses, "%lu", (unsigned long)s->current_uses);
            if (s->max_uses == 0xFFFFFFFFUL)
                lstrcpyA(maxu, "No limit");
            else
                wsprintfA(maxu, "%lu", (unsigned long)s->max_uses);
        } else {
            const struct sh_info1 *s = (const struct sh_info1 *)buf + i;
            sh_text(s->name, name, sizeof name);
            sh_text(s->remark, remark, sizeof remark);
            sh_type(s->type, type);
        }
        if (csv) {
            sh_csv(name, FALSE);
            sh_csv(type, FALSE);
            sh_csv(path, FALSE);
            sh_csv(remark, FALSE);
            sh_csv(uses, FALSE);
            sh_csv(maxu, TRUE);
        } else {
            printf("%-20s %-22s %-36s %s\n", name, type, path, remark);
        }
    }
    if (buf != NULL)
        fre(buf);
    if (!csv)
        printf("\n%lu shares\n", (unsigned long)count);
    return 0;
}
