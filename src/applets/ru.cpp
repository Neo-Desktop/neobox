/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * ru.cpp - The "ru" applet (Registry Usage). Shows how much space a
 * registry key and its subkeys use.
 *
 * The functions are the same as those of RU.
 *
 * Usage: ru [-c] [-l levels] [-n] key
 *   -c  Write CSV.
 *   -l  Also show the subkeys to this depth. The default is 0.
 *   -n  Do not show errors for keys that the applet cannot open.
 *
 * The key starts with a root name, for example "HKLM\Software" or
 * "HKEY_CURRENT_USER\Control Panel". The size of a key is the total of
 * the lengths of its key names, value names and value data.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbutil.h"

/* The totals of one key and its subkeys. */
struct ru_total {
    ULONGLONG size;
    unsigned long keys;
    unsigned long values;
};

/* The options of one run. */
struct ru_opts {
    BOOL csv, quiet;
    int levels;
    unsigned long errors;
};

/*
 * Finds the root key of path, for example HKLM in "HKLM\Software".
 * Sets *rest to the text after the root and its backslash. Returns
 * NULL if the root name is not known.
 */
static HKEY ru_root(const char *path, const char **rest)
{
    static const struct {
        const char *name;
        HKEY key;
    } roots[] = {
        {"HKLM", HKEY_LOCAL_MACHINE},  {"HKEY_LOCAL_MACHINE", HKEY_LOCAL_MACHINE},
        {"HKCU", HKEY_CURRENT_USER},   {"HKEY_CURRENT_USER", HKEY_CURRENT_USER},
        {"HKCR", HKEY_CLASSES_ROOT},   {"HKEY_CLASSES_ROOT", HKEY_CLASSES_ROOT},
        {"HKU", HKEY_USERS},           {"HKEY_USERS", HKEY_USERS},
        {"HKCC", HKEY_CURRENT_CONFIG}, {"HKEY_CURRENT_CONFIG", HKEY_CURRENT_CONFIG},
    };
    size_t i;

    for (i = 0; i < sizeof roots / sizeof roots[0]; i++) {
        size_t n = strlen(roots[i].name);
        if (CompareStringA(LOCALE_SYSTEM_DEFAULT, NORM_IGNORECASE, path, (int)n, roots[i].name,
                           (int)n) == CSTR_EQUAL &&
            (path[n] == '\0' || path[n] == '\\')) {
            *rest = path[n] == '\\' ? path + n + 1 : path + n;
            return roots[i].key;
        }
    }
    return NULL;
}

/*
 * Writes one result line for the key path.
 */
static void ru_line(const struct ru_opts *o, const char *path, const struct ru_total *t)
{
    char size[32];

    nb_format_u64(t->size, size, !o->csv);
    if (o->csv) {
        const char *p;
        printf("%s,%lu,%lu,\"", size, t->keys, t->values);
        for (p = path; *p != '\0'; p++) {
            if (*p == '"')
                putchar('"');
            putchar(*p);
        }
        printf("\"\n");
    } else {
        printf("%14s  %8lu  %8lu  %s\n", size, t->keys, t->values, path);
    }
}

/*
 * Adds the size of the key hk (with the name path) and its subkeys to
 * *t. depth is the level of the key under the start key. Writes a line
 * for each subkey to the depth of -l.
 */
static void ru_walk(struct ru_opts *o, HKEY hk, const char *path, int depth, struct ru_total *t)
{
    char name[256];
    DWORD i, len, data;
    LONG rc;

    /* Values: name length plus data size. */
    for (i = 0;; i++) {
        len = sizeof name;
        data = 0;
        rc = RegEnumValueA(hk, i, name, &len, NULL, NULL, NULL, &data);
        if (rc == ERROR_NO_MORE_ITEMS)
            break;
        if (rc != ERROR_SUCCESS && rc != ERROR_MORE_DATA)
            break;
        t->values++;
        t->size += len + data;
    }
    /* Subkeys. */
    for (i = 0;; i++) {
        char sub[1024];
        struct ru_total st;
        HKEY sk;
        len = sizeof name;
        rc = RegEnumKeyExA(hk, i, name, &len, NULL, NULL, NULL, NULL);
        if (rc == ERROR_NO_MORE_ITEMS)
            break;
        if (rc != ERROR_SUCCESS)
            break;
        t->keys++;
        t->size += len;
        if (strlen(path) + len + 2 > sizeof sub)
            continue;
        wsprintfA(sub, "%s\\%s", path, name);
        rc = RegOpenKeyExA(hk, name, 0, KEY_READ, &sk);
        if (rc != ERROR_SUCCESS) {
            if (!o->quiet)
                nb_win_error("ru", sub, (DWORD)rc);
            o->errors++;
            continue;
        }
        memset(&st, 0, sizeof st);
        ru_walk(o, sk, sub, depth + 1, &st);
        RegCloseKey(sk);
        if (depth < o->levels)
            ru_line(o, sub, &st);
        t->size += st.size;
        t->keys += st.keys;
        t->values += st.values;
    }
}

/*
 * Writes the usage text.
 */
static void ru_usage(void)
{
    fprintf(stderr, "Usage: ru [-c] [-l levels] [-n] key\n"
                    "  -c  Write CSV.\n"
                    "  -l  Also show the subkeys to this depth. The default is 0.\n"
                    "  -n  Do not show errors for keys that the applet cannot open.\n");
}

/*
 * Entry function of the "ru" applet.
 */
int nb_applet_ru(int argc, char **argv)
{
    struct ru_opts o;
    struct ru_total t;
    struct nb_getopt go;
    const char *rest;
    char path[1024];
    unsigned long lv;
    HKEY root, hk;
    LONG rc;
    int c;

    memset(&o, 0, sizeof o);
    memset(&go, 0, sizeof go);
    while ((c = nb_getopt(argc, argv, "cl:n", &go)) != -1) {
        switch (c) {
        case 'c': o.csv = TRUE; break;
        case 'n': o.quiet = TRUE; break;
        case 'l':
            if (!nb_parse_ulong(go.arg, &lv) || lv > 1000) {
                ru_usage();
                return 2;
            }
            o.levels = (int)lv;
            break;
        default: ru_usage(); return 2;
        }
    }
    if (go.index != argc - 1) {
        ru_usage();
        return 2;
    }
    root = ru_root(argv[go.index], &rest);
    if (root == NULL) {
        fprintf(stderr, "ru: \"%s\" does not start with a root key, for example HKLM\n",
                argv[go.index]);
        return 1;
    }
    lstrcpynA(path, argv[go.index], sizeof path);
    while (path[0] != '\0' && path[lstrlenA(path) - 1] == '\\')
        path[lstrlenA(path) - 1] = '\0';
    rc = RegOpenKeyExA(root, rest, 0, KEY_READ, &hk);
    if (rc != ERROR_SUCCESS) {
        nb_win_error("ru", path, (DWORD)rc);
        return 1;
    }
    if (o.csv)
        printf("Size,Subkeys,Values,Path\n");
    else
        printf("%14s  %8s  %8s  %s\n", "Size", "Subkeys", "Values", "Path");
    memset(&t, 0, sizeof t);
    ru_walk(&o, hk, path, 0, &t);
    RegCloseKey(hk);
    ru_line(&o, path, &t);
    return 0;
}
