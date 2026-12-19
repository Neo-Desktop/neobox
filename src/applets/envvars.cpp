/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * envvars.cpp - The "envvars" applet. Shows and changes the stored
 * environment variables of the user and of the system, as the
 * Environment Variables utility of PowerToys does.
 *
 * Usage: envvars [-u | -s | -p] [-c]           Show the variables.
 *        envvars -u|-s set NAME VALUE [-x]     Set a variable.
 *        envvars -u|-s del NAME                Delete a variable.
 *        envvars -u|-s add NAME ITEM [-f]      Add ITEM to a list such as PATH.
 *        envvars -u|-s remove NAME ITEM        Remove ITEM from a list.
 *   -u  The variables of the user (HKCU\Environment).
 *   -s  The variables of the system. On Windows NT you must be an
 *       administrator. On Windows 9x, these are the SET lines of
 *       AUTOEXEC.BAT; the change starts after a restart.
 *   -p  The variables of this process (show only).
 *   -c  Write CSV: scope, name, type and value.
 *   -x  Store the value as REG_EXPAND_SZ. A value with '%' gets this
 *       type automatically.
 *   -f  Add the item at the start of the list, not at the end.
 *
 * After a change on Windows NT, the applet tells the open programs
 * (WM_SETTINGCHANGE). Programs that start later get the new values.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbtext.h"
#include "../lib/nbutil.h"

#define EV_SYSTEM_KEY "SYSTEM\\CurrentControlSet\\Control\\Session Manager\\Environment"
#define EV_VALUE_MAX 32768

/* The settings of one run. */
static struct {
    char scope;  /* 'u', 's', 'p' or 0 for all. */
    BOOL csv;    /* -c */
} ev;

/*
 * Writes one variable as a table row or CSV.
 */
static void ev_print(const char *scope, const char *name, const char *type, const char *value)
{
    if (ev.csv) {
        nb_csv_field(scope, FALSE);
        nb_csv_field(name, FALSE);
        nb_csv_field(type, FALSE);
        nb_csv_field(value, TRUE);
    } else {
        printf("%-7s %-24s %s\n", scope, name, value);
    }
}

/*
 * Gives the root and the key of a registry scope ('u' or 's').
 */
static HKEY ev_root(char scope, const char **key)
{
    *key = scope == 'u' ? "Environment" : EV_SYSTEM_KEY;
    return scope == 'u' ? HKEY_CURRENT_USER : HKEY_LOCAL_MACHINE;
}

/*
 * Gives the path of AUTOEXEC.BAT on the boot drive of Windows 9x.
 */
static void ev_autoexec(char *path)
{
    char dir[MAX_PATH];

    GetWindowsDirectoryA(dir, sizeof dir);
    wsprintfA(path, "%c:\\AUTOEXEC.BAT", dir[0]);
}

/*
 * If line is "SET NAME=VALUE" (any case), gives the position of the
 * name and the value. Returns FALSE for other lines.
 */
static BOOL ev_set_line(const char *line, const char **name, const char **value)
{
    while (*line == ' ' || *line == '\t' || *line == '@')
        line++;
    if (_strnicmp(line, "set", 3) != 0 || (line[3] != ' ' && line[3] != '\t'))
        return FALSE;
    line += 4;
    while (*line == ' ' || *line == '\t')
        line++;
    *name = line;
    *value = strchr(line, '=');
    if (*value == NULL || *value == line)
        return FALSE;
    (*value)++;
    return TRUE;
}

/*
 * Shows the stored variables of a registry scope, or of AUTOEXEC.BAT
 * on Windows 9x.
 */
static void ev_list_scope(char scope)
{
    const char *label = scope == 'u' ? "User" : "System";

    if (nb_is_win9x()) {
        struct nb_lines l;
        char path[MAX_PATH], name[256];
        const char *n, *v;
        int i;
        if (scope == 'u')
            return;
        ev_autoexec(path);
        if (nb_lines_load(path, &l) != NO_ERROR)
            return;
        for (i = 0; i < l.count; i++) {
            if (!ev_set_line(l.line[i], &n, &v))
                continue;
            lstrcpynA(name, n, (int)(v - n) < (int)sizeof name ? (int)(v - n) : (int)sizeof name);
            ev_print(label, name, "SET", v);
        }
        nb_lines_free(&l);
        return;
    }
    {
        const char *keyname;
        HKEY root = ev_root(scope, &keyname), key;
        char name[256];
        char *value = (char *)nb_alloc(EV_VALUE_MAX);
        DWORD i, nlen, vlen, type;
        if (value == NULL || RegOpenKeyExA(root, keyname, 0, KEY_READ, &key) != ERROR_SUCCESS) {
            nb_free(value);
            return;
        }
        for (i = 0;; i++) {
            nlen = sizeof name;
            vlen = EV_VALUE_MAX - 1;
            if (RegEnumValueA(key, i, name, &nlen, NULL, &type, (BYTE *)value, &vlen) !=
                ERROR_SUCCESS)
                break;
            if (type != REG_SZ && type != REG_EXPAND_SZ)
                continue;
            value[vlen < EV_VALUE_MAX ? vlen : EV_VALUE_MAX - 1] = '\0';
            ev_print(label, name, type == REG_EXPAND_SZ ? "REG_EXPAND_SZ" : "REG_SZ", value);
        }
        RegCloseKey(key);
        nb_free(value);
    }
}

/*
 * Shows the variables of this process.
 */
static void ev_list_process(void)
{
    char *block = GetEnvironmentStrings(), *p, name[256];

    if (block == NULL)
        return;
    for (p = block; *p != '\0'; p += lstrlenA(p) + 1) {
        const char *eq = strchr(p + 1, '=');
        if (eq == NULL || *p == '=')
            continue;
        lstrcpynA(name, p, (int)(eq - p) + 1 < (int)sizeof name ? (int)(eq - p) + 1
                                                                 : (int)sizeof name);
        ev_print("Process", name, "", eq + 1);
    }
    FreeEnvironmentStringsA(block);
}

/*
 * Reads a stored variable into value. Returns TRUE if it exists; *type
 * gets REG_SZ or REG_EXPAND_SZ.
 */
static BOOL ev_get(char scope, const char *name, char *value, DWORD size, DWORD *type)
{
    if (nb_is_win9x()) {
        struct nb_lines l;
        char path[MAX_PATH];
        const char *n, *v;
        BOOL found = FALSE;
        int i;
        ev_autoexec(path);
        if (nb_lines_load(path, &l) != NO_ERROR)
            return FALSE;
        for (i = 0; i < l.count; i++)
            if (ev_set_line(l.line[i], &n, &v) && (int)(v - n - 1) == lstrlenA(name) &&
                _strnicmp(n, name, v - n - 1) == 0) {
                lstrcpynA(value, v, size);
                found = TRUE;
            }
        nb_lines_free(&l);
        *type = REG_SZ;
        return found;
    }
    {
        const char *keyname;
        HKEY root = ev_root(scope, &keyname), key;
        DWORD len = size - 1;
        LONG r;
        if (RegOpenKeyExA(root, keyname, 0, KEY_READ, &key) != ERROR_SUCCESS)
            return FALSE;
        r = RegQueryValueExA(key, name, NULL, type, (BYTE *)value, &len);
        RegCloseKey(key);
        if (r != ERROR_SUCCESS || (*type != REG_SZ && *type != REG_EXPAND_SZ))
            return FALSE;
        value[len < size ? len : size - 1] = '\0';
        return TRUE;
    }
}

/*
 * Sets (value not NULL) or deletes (value NULL) a SET line in
 * AUTOEXEC.BAT. Returns NO_ERROR or a Windows error code.
 */
static DWORD ev_put_autoexec(const char *name, const char *value)
{
    struct nb_lines l;
    char path[MAX_PATH], *line;
    const char *n, *v;
    DWORD err;
    int i, at = -1;

    ev_autoexec(path);
    if ((err = nb_lines_load(path, &l)) != NO_ERROR)
        return err;
    for (i = 0; i < l.count; i++) {
        if (ev_set_line(l.line[i], &n, &v) && (int)(v - n - 1) == lstrlenA(name) &&
            _strnicmp(n, name, v - n - 1) == 0) {
            nb_lines_remove(&l, i);
            at = i--;
        }
    }
    if (value != NULL) {
        line = (char *)nb_alloc(lstrlenA(name) + lstrlenA(value) + 8);
        if (line == NULL) {
            nb_lines_free(&l);
            return ERROR_NOT_ENOUGH_MEMORY;
        }
        wsprintfA(line, "SET %s=%s", name, value);
        if (!nb_lines_insert(&l, at >= 0 ? at : l.count, line))
            err = ERROR_NOT_ENOUGH_MEMORY;
        nb_free(line);
    } else if (at < 0) {
        err = ERROR_FILE_NOT_FOUND;
    }
    if (err == NO_ERROR)
        err = nb_lines_save(path, &l, ".neobox-backup");
    nb_lines_free(&l);
    return err;
}

/*
 * Sets (value not NULL) or deletes a stored variable. Returns NO_ERROR
 * or a Windows error code.
 */
static DWORD ev_put(char scope, const char *name, const char *value, BOOL expand)
{
    const char *keyname;
    HKEY root, key;
    LONG r;

    if (nb_is_win9x())
        return ev_put_autoexec(name, value);
    root = ev_root(scope, &keyname);
    r = RegCreateKeyExA(root, keyname, 0, NULL, 0, KEY_SET_VALUE, NULL, &key, NULL);
    if (r != ERROR_SUCCESS)
        return (DWORD)r;
    if (value != NULL)
        r = RegSetValueExA(key, name, 0, expand || strchr(value, '%') ? REG_EXPAND_SZ : REG_SZ,
                           (const BYTE *)value, lstrlenA(value) + 1);
    else
        r = RegDeleteValueA(key, name);
    RegCloseKey(key);
    if (r == ERROR_SUCCESS) {
        DWORD_PTR res;
        SendMessageTimeoutA(HWND_BROADCAST, WM_SETTINGCHANGE, 0, (LPARAM) "Environment",
                            SMTO_ABORTIFHUNG, 5000, &res);
    }
    return (DWORD)r;
}

/*
 * Adds item to the ';' list in value, or removes it (add FALSE). The
 * compare ignores case and a final backslash. Returns FALSE if nothing
 * changes.
 */
static BOOL ev_list_edit(char *value, DWORD size, const char *item, BOOL add, BOOL front)
{
    char *out = (char *)nb_alloc(size), *p = value;
    int ilen = lstrlenA(item), o = 0;
    BOOL found = FALSE;

    if (out == NULL)
        return FALSE;
    while (ilen > 1 && item[ilen - 1] == '\\')
        ilen--;
    while (*p != '\0') {
        char *end = strchr(p, ';');
        int n = end != NULL ? (int)(end - p) : lstrlenA(p), cmp = n;
        while (cmp > 1 && p[cmp - 1] == '\\')
            cmp--;
        if (cmp == ilen && _strnicmp(p, item, ilen) == 0) {
            found = TRUE;
            if (!add) {
                p += n + (end != NULL ? 1 : 0);
                continue;
            }
        }
        if (n > 0 && o + n + 2 < (int)size) {
            if (o > 0)
                out[o++] = ';';
            memcpy(out + o, p, n);
            o += n;
        }
        p += n + (end != NULL ? 1 : 0);
    }
    out[o] = '\0';
    if (add && !found) {
        if (lstrlenA(out) + lstrlenA(item) + 2 >= (int)size) {
            nb_free(out);
            return FALSE;
        }
        if (front) {
            wsprintfA(value, "%s%s%s", item, out[0] != '\0' ? ";" : "", out);
        } else {
            lstrcpyA(value, out);
            if (o > 0)
                lstrcatA(value, ";");
            lstrcatA(value, item);
        }
    } else if (!add && found) {
        lstrcpyA(value, out);
    }
    nb_free(out);
    return add ? !found : found;
}

/*
 * Writes the usage text to standard error.
 */
static void ev_usage(void)
{
    fprintf(stderr, "Usage: envvars [-u | -s | -p] [-c]\n"
                    "       envvars -u|-s set NAME VALUE [-x]\n"
                    "       envvars -u|-s del NAME\n"
                    "       envvars -u|-s add NAME ITEM [-f]\n"
                    "       envvars -u|-s remove NAME ITEM\n");
}

/*
 * Entry function of the "envvars" applet.
 */
int nb_applet_envvars(int argc, char **argv)
{
    struct nb_getopt go;
    BOOL expand = FALSE, front = FALSE;
    const char *cmd, *name;
    char *value;
    DWORD err = NO_ERROR, type = REG_SZ;
    int c, n;

    memset(&go, 0, sizeof go);
    memset(&ev, 0, sizeof ev);
    for (;;) {
        c = nb_getopt(argc, argv, "uspcxf", &go);
        if (c == -1)
            break;
        switch (c) {
        case 'u': case 's': case 'p': ev.scope = (char)c; break;
        case 'c': ev.csv = TRUE; break;
        case 'x': expand = TRUE; break;
        case 'f': front = TRUE; break;
        default: ev_usage(); return 2;
        }
    }
    /* -x and -f can come at the end. */
    while (argc > go.index && (lstrcmpA(argv[argc - 1], "-x") == 0 ||
                               lstrcmpA(argv[argc - 1], "-f") == 0)) {
        if (argv[argc - 1][1] == 'x')
            expand = TRUE;
        else
            front = TRUE;
        argc--;
    }
    n = argc - go.index;
    if (n == 0) {
        if (ev.csv)
            printf("\"Scope\",\"Name\",\"Type\",\"Value\"\n");
        else
            printf("%-7s %-24s %s\n", "Scope", "Name", "Value");
        if (ev.scope == 0 || ev.scope == 'u')
            ev_list_scope('u');
        if (ev.scope == 0 || ev.scope == 's')
            ev_list_scope('s');
        if (ev.scope == 0 || ev.scope == 'p')
            ev_list_process();
        return 0;
    }
    cmd = argv[go.index];
    if ((ev.scope != 'u' && ev.scope != 's') ||
        !((lstrcmpiA(cmd, "set") == 0 && n == 3) || (lstrcmpiA(cmd, "del") == 0 && n == 2) ||
          ((lstrcmpiA(cmd, "add") == 0 || lstrcmpiA(cmd, "remove") == 0) && n == 3))) {
        ev_usage();
        return 2;
    }
    name = argv[go.index + 1];
    if (name[0] == '\0' || strchr(name, '=') != NULL) {
        fprintf(stderr, "envvars: %s is not a valid name\n", name);
        return 2;
    }
    if (nb_is_win9x() && ev.scope == 'u') {
        fprintf(stderr, "envvars: Windows 9x has no user variables; use -s\n");
        return 1;
    }
    value = (char *)nb_alloc(EV_VALUE_MAX);
    if (value == NULL) {
        fprintf(stderr, "envvars: not sufficient memory\n");
        return 1;
    }
    if (lstrcmpiA(cmd, "set") == 0) {
        err = ev_put(ev.scope, name, argv[go.index + 2], expand);
    } else if (lstrcmpiA(cmd, "del") == 0) {
        err = ev_put(ev.scope, name, NULL, FALSE);
    } else {
        BOOL add = lstrcmpiA(cmd, "add") == 0;
        if (!ev_get(ev.scope, name, value, EV_VALUE_MAX, &type))
            value[0] = '\0';
        if (!ev_list_edit(value, EV_VALUE_MAX, argv[go.index + 2], add, front)) {
            printf("%s %s %s; nothing changes.\n", name,
                   add ? "already contains" : "does not contain", argv[go.index + 2]);
            nb_free(value);
            return 0;
        }
        err = value[0] != '\0' ? ev_put(ev.scope, name, value, type == REG_EXPAND_SZ)
                               : ev_put(ev.scope, name, NULL, FALSE);
    }
    nb_free(value);
    if (err != NO_ERROR) {
        nb_win_error("envvars", err == ERROR_ACCESS_DENIED
                                    ? "cannot change the variable (run as an administrator)"
                                    : name,
                     err);
        return 1;
    }
    printf(nb_is_win9x() ? "Changed %s in AUTOEXEC.BAT. Restart Windows to use it.\n"
                         : "Changed %s.\n",
           name);
    return 0;
}
