/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * uninstall.cpp - The "uninstall" applet. Shows the installed programs.
 *
 * The functions are the same as those of InstalledAppView and
 * MyUninstaller.
 *
 * Usage: uninstall [-s] [-c] [text]
 *   -s    Also show system components and updates.
 *   -c    Write CSV.
 *   text  Show only the programs with this text in the name or the
 *         publisher.
 *
 * The list comes from the Uninstall keys of the registry:
 * HKLM and HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall",
 * and on 64-bit Windows also the 32-bit view of HKLM.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbutil.h"

#define UN_KEY "Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall"
#define UN_WOW64_32KEY 0x0200
#define UN_WOW64_64KEY 0x0100

/* The options of one run. */
struct un_opts {
    BOOL system, csv;
    const char *filter;
    unsigned long shown;
};

/*
 * Returns TRUE if text has needle, with no difference between capital
 * and small letters.
 */
static BOOL un_has(const char *text, const char *needle)
{
    size_t n = strlen(needle), i, len = strlen(text);

    for (i = 0; i + n <= len; i++)
        if (CompareStringA(LOCALE_SYSTEM_DEFAULT, NORM_IGNORECASE, text + i, (int)n, needle,
                           (int)n) == CSTR_EQUAL)
            return TRUE;
    return FALSE;
}

/*
 * Writes a CSV field: in quotes, with each quote doubled.
 */
static void un_csv(const char *text, BOOL last)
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
 * Reads a string value of the key hk into buf (size bytes). Sets buf to
 * "" if the value is not present or is not a string.
 */
static void un_value(HKEY hk, const char *name, char *buf, DWORD size)
{
    DWORD type = 0, len = size - 1;

    buf[0] = '\0';
    if (RegQueryValueExA(hk, name, NULL, &type, (BYTE *)buf, &len) != ERROR_SUCCESS ||
        (type != REG_SZ && type != REG_EXPAND_SZ)) {
        buf[0] = '\0';
        return;
    }
    buf[len < size ? len : size - 1] = '\0';
}

/*
 * Converts an install date "yyyymmdd" into "yyyy-mm-dd" in place. Other
 * text stays the same.
 */
static void un_date(char *d)
{
    int i;

    if (strlen(d) != 8)
        return;
    for (i = 0; i < 8; i++)
        if (d[i] < '0' || d[i] > '9')
            return;
    d[10] = '\0';
    d[9] = d[7];
    d[8] = d[6];
    d[7] = '-';
    d[6] = d[5];
    d[5] = d[4];
    d[4] = '-';
}

/*
 * Writes the programs of one Uninstall key. root is HKLM or HKCU. sam
 * adds a registry view flag to KEY_READ. where names the key for the
 * output, for example "HKLM" or "HKLM (32-bit)".
 */
static void un_list(struct un_opts *o, HKEY root, REGSAM sam, const char *where)
{
    HKEY hk;
    DWORD i;

    if (RegOpenKeyExA(root, UN_KEY, 0, KEY_READ | sam, &hk) != ERROR_SUCCESS)
        return;
    for (i = 0;; i++) {
        char sub[256], name[512], ver[128], pub[256], date[32], cmd[1024];
        DWORD len = sizeof sub, sys = 0, type, dsize = sizeof sys;
        HKEY pk;
        LONG rc = RegEnumKeyExA(hk, i, sub, &len, NULL, NULL, NULL, NULL);
        if (rc == ERROR_NO_MORE_ITEMS || (rc != ERROR_SUCCESS && rc != ERROR_MORE_DATA))
            break;
        if (rc != ERROR_SUCCESS || RegOpenKeyExA(hk, sub, 0, KEY_READ | sam, &pk) != ERROR_SUCCESS)
            continue;
        un_value(pk, "DisplayName", name, sizeof name);
        if (RegQueryValueExA(pk, "SystemComponent", NULL, &type, (BYTE *)&sys, &dsize) !=
                ERROR_SUCCESS ||
            type != REG_DWORD)
            sys = 0;
        un_value(pk, "ParentKeyName", cmd, sizeof cmd);
        if (name[0] == '\0' || (!o->system && (sys != 0 || cmd[0] != '\0'))) {
            RegCloseKey(pk);
            continue;
        }
        un_value(pk, "DisplayVersion", ver, sizeof ver);
        un_value(pk, "Publisher", pub, sizeof pub);
        un_value(pk, "InstallDate", date, sizeof date - 2);
        un_date(date);
        un_value(pk, "UninstallString", cmd, sizeof cmd);
        RegCloseKey(pk);
        if (o->filter != NULL && !un_has(name, o->filter) && !un_has(pub, o->filter))
            continue;
        if (o->csv) {
            un_csv(name, FALSE);
            un_csv(ver, FALSE);
            un_csv(pub, FALSE);
            un_csv(date, FALSE);
            un_csv(where, FALSE);
            un_csv(sub, FALSE);
            un_csv(cmd, TRUE);
        } else {
            printf("%s\n", name);
            if (ver[0] != '\0')
                printf("    Version:    %s\n", ver);
            if (pub[0] != '\0')
                printf("    Publisher:  %s\n", pub);
            if (date[0] != '\0')
                printf("    Installed:  %s\n", date);
            printf("    Key:        %s\\%s\n", where, sub);
            if (cmd[0] != '\0')
                printf("    Uninstall:  %s\n", cmd);
        }
        o->shown++;
    }
    RegCloseKey(hk);
}

/*
 * Writes the usage text.
 */
static void un_usage(void)
{
    fprintf(stderr, "Usage: uninstall [-s] [-c] [text]\n"
                    "  -s    Also show system components and updates.\n"
                    "  -c    Write CSV.\n"
                    "  text  Show only the programs with this text in the name or the publisher.\n");
}

/*
 * Entry function of the "uninstall" applet.
 */
int nb_applet_uninstall(int argc, char **argv)
{
    struct un_opts o;
    struct nb_getopt go;
    int c;

    memset(&o, 0, sizeof o);
    memset(&go, 0, sizeof go);
    while ((c = nb_getopt(argc, argv, "sc", &go)) != -1) {
        switch (c) {
        case 's': o.system = TRUE; break;
        case 'c': o.csv = TRUE; break;
        default: un_usage(); return 2;
        }
    }
    if (go.index < argc - 1) {
        un_usage();
        return 2;
    }
    if (go.index == argc - 1)
        o.filter = argv[go.index];
    if (o.csv)
        printf("\"Name\",\"Version\",\"Publisher\",\"Install date\",\"Root\",\"Key\","
               "\"Uninstall command\"\n");
    if (nb_is_64bit_os()) {
        un_list(&o, HKEY_LOCAL_MACHINE, UN_WOW64_64KEY, "HKLM");
        un_list(&o, HKEY_LOCAL_MACHINE, UN_WOW64_32KEY, "HKLM (32-bit)");
    } else {
        un_list(&o, HKEY_LOCAL_MACHINE, 0, "HKLM");
    }
    un_list(&o, HKEY_CURRENT_USER, 0, "HKCU");
    if (!o.csv)
        printf("\n%lu programs\n", o.shown);
    return 0;
}
