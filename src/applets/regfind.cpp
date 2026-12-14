/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * regfind.cpp - The "regfind" applet. Finds text in the registry.
 *
 * The functions are the same as those of RegScanner.
 *
 * Usage: regfind [-k] [-v] [-d] [-x] [-c] key text
 *   -k  Find the text in key names.
 *   -v  Find the text in value names.
 *   -d  Find the text in value data.
 *   -x  The full name or data must be the same as the text.
 *   -c  Write CSV.
 *
 * Without -k, -v and -d, the applet finds the text in all three. The
 * key starts with a root name, for example "HKLM\Software" or "HKCU".
 * The applet compares text with no difference between capital and
 * small letters. It compares string data and DWORD values, as decimal
 * text and as "0x" hexadecimal text.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbutil.h"

#define RF_DATA_MAX 16384

/* The options of one run. */
struct rf_opts {
    BOOL keys, names, data, exact, csv;
    const char *text;
    unsigned long found, errors;
    BYTE buf[RF_DATA_MAX + 2];
    char name[16384];        /* Value or key name. rf_walk uses it again at each level. */
    char shown[RF_DATA_MAX]; /* Data as text. */
};

/*
 * Finds the root key of path, for example HKLM in "HKLM\Software".
 * Sets *rest to the text after the root and its backslash. Returns
 * NULL if the root name is not known.
 */
static HKEY rf_root(const char *path, const char **rest)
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
 * Returns TRUE if text agrees with the search text of o: the same text
 * with -x, else text that contains it. Ignores case.
 */
static BOOL rf_match(const struct rf_opts *o, const char *text, size_t len)
{
    size_t n = strlen(o->text), i;

    if (o->exact)
        return len == n && CompareStringA(LOCALE_SYSTEM_DEFAULT, NORM_IGNORECASE, text, (int)len,
                                          o->text, (int)n) == CSTR_EQUAL;
    for (i = 0; i + n <= len; i++)
        if (CompareStringA(LOCALE_SYSTEM_DEFAULT, NORM_IGNORECASE, text + i, (int)n, o->text,
                           (int)n) == CSTR_EQUAL)
            return TRUE;
    return FALSE;
}

/*
 * Returns the name of a registry value type.
 */
static const char *rf_type(DWORD t)
{
    switch (t) {
    case REG_SZ: return "REG_SZ";
    case REG_EXPAND_SZ: return "REG_EXPAND_SZ";
    case REG_MULTI_SZ: return "REG_MULTI_SZ";
    case REG_DWORD: return "REG_DWORD";
    case REG_QWORD: return "REG_QWORD";
    case REG_BINARY: return "REG_BINARY";
    case REG_NONE: return "REG_NONE";
    default: return "REG_OTHER";
    }
}

/*
 * Writes value data as text into out (size bytes). Strings stay the
 * same; the parts of a REG_MULTI_SZ value get " | " between them.
 * DWORD values show as "0x... (decimal)". Other data shows as the
 * first bytes in hexadecimal. Returns the length of the text.
 */
static size_t rf_data_text(DWORD type, const BYTE *d, DWORD len, char *out, size_t size)
{
    size_t n = 0;
    DWORD i;

    out[0] = '\0';
    if (type == REG_SZ || type == REG_EXPAND_SZ || type == REG_MULTI_SZ) {
        for (i = 0; i < len && n + 4 < size; i++) {
            if (d[i] == '\0') {
                if (type != REG_MULTI_SZ || i + 1 >= len || d[i + 1] == '\0')
                    break;
                memcpy(out + n, " | ", 3);
                n += 3;
            } else {
                out[n++] = (char)d[i];
            }
        }
        out[n] = '\0';
        return n;
    }
    if (type == REG_DWORD && len >= 4) {
        DWORD v = (DWORD)d[0] | ((DWORD)d[1] << 8) | ((DWORD)d[2] << 16) | ((DWORD)d[3] << 24);
        return (size_t)wsprintfA(out, "0x%08lx (%lu)", (unsigned long)v, (unsigned long)v);
    }
    for (i = 0; i < len && i < 32 && n + 4 < size; i++)
        n += (size_t)wsprintfA(out + n, "%02X ", d[i]);
    if (len > 32 && n + 4 < size)
        n += (size_t)wsprintfA(out + n, "...");
    while (n > 0 && out[n - 1] == ' ')
        out[--n] = '\0';
    return n;
}

/*
 * Returns TRUE if the data of a value agrees with the search text.
 * Compares strings, and DWORD values as decimal and as "0x" text.
 */
static BOOL rf_data_match(const struct rf_opts *o, DWORD type, const char *text, size_t n,
                          const BYTE *d, DWORD len)
{
    if (type == REG_SZ || type == REG_EXPAND_SZ || type == REG_MULTI_SZ)
        return rf_match(o, text, n);
    if (type == REG_DWORD && len >= 4) {
        char t[16];
        DWORD v = (DWORD)d[0] | ((DWORD)d[1] << 8) | ((DWORD)d[2] << 16) | ((DWORD)d[3] << 24);
        wsprintfA(t, "%lu", (unsigned long)v);
        if (rf_match(o, t, strlen(t)))
            return TRUE;
        wsprintfA(t, "0x%lx", (unsigned long)v);
        return rf_match(o, t, strlen(t));
    }
    return FALSE;
}

/*
 * Writes a CSV field: in quotes, with each quote doubled.
 */
static void rf_csv(const char *text, BOOL last)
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
 * Writes one result. what is "Key", "Name" or "Data". For a key, name,
 * type and data are "".
 */
static void rf_result(struct rf_opts *o, const char *what, const char *path, const char *name,
                      const char *type, const char *data)
{
    if (o->csv) {
        rf_csv(what, FALSE);
        rf_csv(path, FALSE);
        rf_csv(name, FALSE);
        rf_csv(type, FALSE);
        rf_csv(data, TRUE);
    } else if (type[0] == '\0') {
        printf("%s\n", path);
    } else {
        printf("%s\n    %s  %s  %s\n", path, name[0] != '\0' ? name : "(Default)", type, data);
    }
    o->found++;
}

/*
 * Finds the text in the values and the subkeys of the key hk (with the
 * name path).
 */
static void rf_walk(struct rf_opts *o, HKEY hk, const char *path)
{
    char *name = o->name, *shown = o->shown;
    DWORD i;

    if (o->names || o->data) {
        for (i = 0;; i++) {
            DWORD nlen = sizeof o->name, dlen = RF_DATA_MAX, type = 0;
            BOOL by_name, by_data;
            size_t tlen;
            LONG rc = RegEnumValueA(hk, i, name, &nlen, NULL, &type, o->buf, &dlen);
            if (rc == ERROR_NO_MORE_ITEMS)
                break;
            if (rc == ERROR_MORE_DATA) {
                /* Data larger than the buffer: compare the name only. */
                nlen = sizeof o->name;
                dlen = 0;
                if (RegEnumValueA(hk, i, name, &nlen, NULL, &type, NULL, NULL) != ERROR_SUCCESS)
                    continue;
            } else if (rc != ERROR_SUCCESS) {
                break;
            }
            o->buf[dlen < RF_DATA_MAX ? dlen : RF_DATA_MAX] = 0;
            tlen = rf_data_text(type, o->buf, dlen, shown, sizeof o->shown);
            by_name = o->names && rf_match(o, name, nlen);
            by_data = o->data && dlen > 0 && rf_data_match(o, type, shown, tlen, o->buf, dlen);
            if (by_name || by_data)
                rf_result(o, by_name ? "Name" : "Data", path, name, rf_type(type), shown);
        }
    }
    for (i = 0;; i++) {
        char sub[2048];
        DWORD nlen = 256;
        HKEY sk;
        LONG rc = RegEnumKeyExA(hk, i, name, &nlen, NULL, NULL, NULL, NULL);
        if (rc == ERROR_NO_MORE_ITEMS || (rc != ERROR_SUCCESS && rc != ERROR_MORE_DATA))
            break;
        if (rc != ERROR_SUCCESS || strlen(path) + nlen + 2 > sizeof sub)
            continue;
        wsprintfA(sub, "%s\\%s", path, name);
        if (o->keys && rf_match(o, name, nlen))
            rf_result(o, "Key", sub, "", "", "");
        if (RegOpenKeyExA(hk, name, 0, KEY_READ, &sk) != ERROR_SUCCESS) {
            o->errors++;
            continue;
        }
        rf_walk(o, sk, sub);
        RegCloseKey(sk);
    }
}

/*
 * Writes the usage text.
 */
static void rf_usage(void)
{
    fprintf(stderr, "Usage: regfind [-k] [-v] [-d] [-x] [-c] key text\n"
                    "  -k  Find the text in key names.\n"
                    "  -v  Find the text in value names.\n"
                    "  -d  Find the text in value data.\n"
                    "  -x  The full name or data must be the same as the text.\n"
                    "  -c  Write CSV.\n");
}

/*
 * Entry function of the "regfind" applet.
 */
int nb_applet_regfind(int argc, char **argv)
{
    static struct rf_opts o; /* Static: the data buffer is large. */
    struct nb_getopt go;
    const char *rest;
    char path[1024];
    BOOL bad = FALSE;
    HKEY root, hk;
    LONG rc;
    int c;

    memset(&o, 0, sizeof o);
    memset(&go, 0, sizeof go);
    while ((c = nb_getopt(argc, argv, "kvdxc", &go)) != -1) {
        switch (c) {
        case 'k': o.keys = TRUE; break;
        case 'v': o.names = TRUE; break;
        case 'd': o.data = TRUE; break;
        case 'x': o.exact = TRUE; break;
        case 'c': o.csv = TRUE; break;
        default: bad = TRUE; break;
        }
    }
    if (bad || go.index != argc - 2 || argv[argc - 1][0] == '\0') {
        rf_usage();
        return 2;
    }
    if (!o.keys && !o.names && !o.data)
        o.keys = o.names = o.data = TRUE;
    o.text = argv[argc - 1];
    root = rf_root(argv[go.index], &rest);
    if (root == NULL) {
        fprintf(stderr, "regfind: \"%s\" does not start with a root key, for example HKLM\n",
                argv[go.index]);
        return 1;
    }
    lstrcpynA(path, argv[go.index], sizeof path);
    while (path[0] != '\0' && path[lstrlenA(path) - 1] == '\\')
        path[lstrlenA(path) - 1] = '\0';
    rc = RegOpenKeyExA(root, rest, 0, KEY_READ, &hk);
    if (rc != ERROR_SUCCESS) {
        nb_win_error("regfind", path, (DWORD)rc);
        return 1;
    }
    if (o.csv)
        printf("\"Match\",\"Key\",\"Name\",\"Type\",\"Data\"\n");
    rf_walk(&o, hk, path);
    RegCloseKey(hk);
    if (!o.csv)
        printf("\n%lu matches\n", o.found);
    return 0;
}
