/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * assoc.cpp - The "assoc" applet. Shows the file types and the programs
 * that open them.
 *
 * The functions are the same as those of the list of FileTypesMan.
 *
 * Usage: assoc [-c] [-a] [extension]
 *   -c         Write CSV.
 *   -a         Also show extensions that have no program.
 *   extension  Show only this extension, for example ".txt" or "txt".
 *
 * For each extension, the applet shows the type (ProgID), the
 * description, the MIME type, the perceived type and the command of
 * the default verb. The applet reads HKCU\Software\Classes first and
 * then HKLM\Software\Classes, as Windows does. On Windows Vista and
 * later, a "UserChoice" in Explorer\FileExts changes the type.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbutil.h"

#define AS_USERCHOICE "Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\FileExts\\"

/* The data of one extension. */
struct as_info {
    char ext[64];
    char progid[256];
    char desc[256];
    char mime[128];
    char perceived[64];
    char verb[64];
    char command[1024];
};

/* The options of one run. */
struct as_opts {
    BOOL csv, all;
    unsigned long shown;
};

/*
 * Reads the string value name (NULL for the default value) of the
 * class key sub into out (size bytes). Reads HKCU\Software\Classes
 * first, then HKLM\Software\Classes. Returns TRUE if the value is
 * present and not empty.
 */
static BOOL as_class_value(const char *sub, const char *name, char *out, DWORD size)
{
    static const HKEY roots[2] = {HKEY_CURRENT_USER, HKEY_LOCAL_MACHINE};
    char path[1024];
    int i;

    out[0] = '\0';
    if (snprintf(path, sizeof path, "Software\\Classes\\%s", sub) >= (int)sizeof path)
        return FALSE;
    for (i = 0; i < 2; i++) {
        DWORD type, len = size - 1;
        HKEY hk;
        LONG rc;
        if (RegOpenKeyExA(roots[i], path, 0, KEY_READ, &hk) != ERROR_SUCCESS)
            continue;
        rc = RegQueryValueExA(hk, name, NULL, &type, (BYTE *)out, &len);
        RegCloseKey(hk);
        if (rc == ERROR_SUCCESS && (type == REG_SZ || type == REG_EXPAND_SZ) && len > 0) {
            out[len < size ? len : size - 1] = '\0';
            if (out[0] != '\0')
                return TRUE;
        }
        out[0] = '\0';
    }
    return FALSE;
}

/*
 * Reads the data of the extension ext (with the dot) into *a. Returns
 * TRUE if the extension has a program command.
 */
static BOOL as_read(const char *ext, struct as_info *a)
{
    char key[512];
    HKEY hk;

    memset(a, 0, sizeof *a);
    lstrcpynA(a->ext, ext, sizeof a->ext);
    as_class_value(ext, NULL, a->progid, sizeof a->progid);
    as_class_value(ext, "Content Type", a->mime, sizeof a->mime);
    as_class_value(ext, "PerceivedType", a->perceived, sizeof a->perceived);
    /* A UserChoice (Vista and later) has priority. */
    if (snprintf(key, sizeof key, AS_USERCHOICE "%s\\UserChoice", ext) < (int)sizeof key &&
        RegOpenKeyExA(HKEY_CURRENT_USER, key, 0, KEY_READ, &hk) == ERROR_SUCCESS) {
        char pid[256];
        DWORD type, len = sizeof pid - 1;
        if (RegQueryValueExA(hk, "ProgId", NULL, &type, (BYTE *)pid, &len) == ERROR_SUCCESS &&
            type == REG_SZ && len > 1) {
            pid[len] = '\0';
            lstrcpynA(a->progid, pid, sizeof a->progid);
        }
        RegCloseKey(hk);
    }
    /* The program can be on the type or on the extension itself. */
    {
        const char *owners[2];
        int i;
        owners[0] = a->progid[0] != '\0' ? a->progid : ext;
        owners[1] = ext;
        if (a->progid[0] != '\0') {
            snprintf(key, sizeof key, "%s", a->progid);
            as_class_value(key, NULL, a->desc, sizeof a->desc);
        }
        for (i = 0; i < 2 && a->command[0] == '\0'; i++) {
            char verb[64] = "";
            snprintf(key, sizeof key, "%s\\shell", owners[i]);
            if (!as_class_value(key, NULL, verb, sizeof verb))
                lstrcpyA(verb, "open");
            snprintf(key, sizeof key, "%s\\shell\\%s\\command", owners[i], verb);
            if (as_class_value(key, NULL, a->command, sizeof a->command))
                lstrcpynA(a->verb, verb, sizeof a->verb);
        }
    }
    return a->command[0] != '\0';
}

/*
 * Writes a CSV field: in quotes, with each quote doubled.
 */
static void as_csv(const char *text, BOOL last)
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
 * Writes the data of one extension.
 */
static void as_show(struct as_opts *o, const struct as_info *a)
{
    if (o->csv) {
        as_csv(a->ext, FALSE);
        as_csv(a->progid, FALSE);
        as_csv(a->desc, FALSE);
        as_csv(a->mime, FALSE);
        as_csv(a->perceived, FALSE);
        as_csv(a->verb, FALSE);
        as_csv(a->command, TRUE);
    } else {
        printf("%s", a->ext);
        if (a->progid[0] != '\0')
            printf("  (%s)", a->progid);
        if (a->desc[0] != '\0')
            printf("  %s", a->desc);
        printf("\n");
        if (a->mime[0] != '\0')
            printf("    MIME type:      %s\n", a->mime);
        if (a->perceived[0] != '\0')
            printf("    Perceived type: %s\n", a->perceived);
        if (a->command[0] != '\0')
            printf("    %-15s %s\n", a->verb[0] != '\0' ? a->verb : "open", a->command);
    }
    o->shown++;
}

/*
 * Entry function of the "assoc" applet.
 */
int nb_applet_assoc(int argc, char **argv)
{
    struct as_opts o;
    struct as_info a;
    struct nb_getopt go;
    BOOL bad = FALSE;
    DWORD i;
    int c;

    memset(&o, 0, sizeof o);
    memset(&go, 0, sizeof go);
    while ((c = nb_getopt(argc, argv, "ca", &go)) != -1) {
        switch (c) {
        case 'c': o.csv = TRUE; break;
        case 'a': o.all = TRUE; break;
        default: bad = TRUE; break;
        }
    }
    if (bad || go.index < argc - 1) {
        fprintf(stderr, "Usage: assoc [-c] [-a] [extension]\n"
                        "  -c         Write CSV.\n"
                        "  -a         Also show extensions that have no program.\n"
                        "  extension  Show only this extension, for example .txt.\n");
        return 2;
    }
    if (o.csv)
        printf("\"Extension\",\"Type\",\"Description\",\"MIME type\",\"Perceived type\","
               "\"Verb\",\"Command\"\n");
    if (go.index == argc - 1) {
        char ext[64];
        const char *in = argv[go.index];
        snprintf(ext, sizeof ext, "%s%s", in[0] == '.' ? "" : ".", in);
        if (!as_read(ext, &a) && a.progid[0] == '\0' && a.mime[0] == '\0') {
            fprintf(stderr, "assoc: no file type for %s\n", ext);
            return 1;
        }
        as_show(&o, &a);
        return 0;
    }
    for (i = 0;; i++) {
        char name[256];
        DWORD len = sizeof name;
        LONG rc = RegEnumKeyExA(HKEY_CLASSES_ROOT, i, name, &len, NULL, NULL, NULL, NULL);
        if (rc == ERROR_NO_MORE_ITEMS || (rc != ERROR_SUCCESS && rc != ERROR_MORE_DATA))
            break;
        if (rc != ERROR_SUCCESS || name[0] != '.')
            continue;
        if (as_read(name, &a) || o.all)
            as_show(&o, &a);
    }
    if (!o.csv)
        printf("\n%lu file types\n", o.shown);
    return 0;
}
