/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * regpreview.cpp - The "regpreview" applet. Shows what a .reg file
 * contains and how it differs from the registry, before you import it,
 * as Registry Preview of PowerToys does.
 *
 * Usage: regpreview [-d] FILE      Show the keys and values as a tree.
 *        regpreview -w [-y] FILE   Write the file into the registry
 *                                  (asks first).
 *
 * Each line has a mark:
 *   =  The registry has the same value.
 *   *  The registry has another value.
 *   +  The registry does not have it (a new key or value).
 *   -  The file deletes it.
 * -d shows only the lines that change the registry.
 *
 * The applet reads REGEDIT4 files (ANSI) and "Windows Registry Editor
 * Version 5.00" files (UTF-16 or ANSI).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbtext.h"
#include "../lib/nbutil.h"

#define RP_MAX_DATA 65536 /* The largest value data. */

/* The options and counters of one run. */
struct rp_run {
    BOOL diff_only;   /* -d */
    BOOL write;       /* -w */
    BOOL quiet;       /* Show nothing (the write run after the preview). */
    unsigned long changes; /* The lines that change the registry. */
    unsigned long errors;  /* The lines with errors. */
    HKEY key;         /* The open key of the section, or NULL. */
    BOOL key_new;     /* The key of the section does not exist yet. */
    BOOL key_delete;  /* The section deletes the key. */
};

/* The root key names. */
static const struct {
    const char *name;
    HKEY key;
} rp_roots[] = {
    {"HKEY_LOCAL_MACHINE", HKEY_LOCAL_MACHINE}, {"HKLM", HKEY_LOCAL_MACHINE},
    {"HKEY_CURRENT_USER", HKEY_CURRENT_USER},   {"HKCU", HKEY_CURRENT_USER},
    {"HKEY_CLASSES_ROOT", HKEY_CLASSES_ROOT},   {"HKCR", HKEY_CLASSES_ROOT},
    {"HKEY_USERS", HKEY_USERS},                 {"HKU", HKEY_USERS},
    {"HKEY_CURRENT_CONFIG", HKEY_CURRENT_CONFIG}, {"HKCC", HKEY_CURRENT_CONFIG},
};

/*
 * Splits "ROOT\sub\key" into the root key and the subkey. Returns
 * FALSE if the root is not known.
 */
static BOOL rp_split_key(const char *path, HKEY *root, const char **sub)
{
    size_t i;

    for (i = 0; i < sizeof rp_roots / sizeof rp_roots[0]; i++) {
        size_t n = strlen(rp_roots[i].name);
        if (_strnicmp(path, rp_roots[i].name, n) == 0 && (path[n] == '\\' || path[n] == '\0')) {
            *root = rp_roots[i].key;
            *sub = path[n] == '\\' ? path + n + 1 : path + n;
            return TRUE;
        }
    }
    return FALSE;
}

/*
 * Reads a .reg file into one ANSI text. Returns an nb_alloc text, or
 * NULL.
 */
static char *rp_read(const char *path)
{
    HANDLE f = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    DWORD size, got = 0;
    unsigned char *buf;

    if (f == INVALID_HANDLE_VALUE)
        return NULL;
    size = GetFileSize(f, NULL);
    buf = size != INVALID_FILE_SIZE ? (unsigned char *)nb_alloc((size_t)size + 2) : NULL;
    if (buf != NULL && (!ReadFile(f, buf, size, &got, NULL) || got != size)) {
        nb_free(buf);
        buf = NULL;
    }
    CloseHandle(f);
    if (buf == NULL)
        return NULL;
    buf[size] = buf[size + 1] = 0;
    if (size >= 2 && buf[0] == 0xFF && buf[1] == 0xFE) {
        int n = WideCharToMultiByte(CP_ACP, 0, (const WCHAR *)(buf + 2), -1, NULL, 0, NULL, NULL);
        char *a = n > 0 ? (char *)nb_alloc((size_t)n) : NULL;
        if (a != NULL)
            WideCharToMultiByte(CP_ACP, 0, (const WCHAR *)(buf + 2), -1, a, n, NULL, NULL);
        nb_free(buf);
        return a;
    }
    return (char *)buf;
}

/*
 * Reads a quoted .reg string at p (after the quote) into out. Returns
 * the position after the end quote, or NULL.
 */
static const char *rp_string(const char *p, struct nb_sbuf *out)
{
    while (*p != '"') {
        if (*p == '\0')
            return NULL;
        if (*p == '\\' && p[1] != '\0')
            p++;
        nb_sb_addc(out, *p++);
    }
    return p + 1;
}

/*
 * Reads the hex bytes "a0,0b,..." at p into data. Returns the number
 * of bytes, or -1 on error.
 */
static long rp_hex(const char *p, BYTE *data, long max)
{
    long n = 0;

    while (*p != '\0') {
        char *end;
        unsigned long v;
        while (*p == ' ' || *p == ',')
            p++;
        if (*p == '\0')
            break;
        v = strtoul(p, &end, 16);
        if (end == p || v > 255 || n >= max)
            return -1;
        data[n++] = (BYTE)v;
        p = end;
    }
    return n;
}

/*
 * Reads the data part of a value line ("text", dword:..., hex:...,
 * hex(N):... or -) into type, data and *size. Returns FALSE on error.
 * *del becomes TRUE for "-".
 */
static BOOL rp_data(const char *p, DWORD *type, BYTE *data, DWORD *size, BOOL *del)
{
    *del = FALSE;
    if (*p == '-' && p[1] == '\0') {
        *del = TRUE;
        return TRUE;
    }
    if (*p == '"') {
        struct nb_sbuf s = {NULL, 0, 0, FALSE};
        if (rp_string(p + 1, &s) == NULL || s.len + 1 > RP_MAX_DATA) {
            nb_sb_free(&s);
            return FALSE;
        }
        *type = REG_SZ;
        *size = (DWORD)s.len + 1;
        memcpy(data, nb_sb_text(&s), *size);
        nb_sb_free(&s);
        return TRUE;
    }
    if (_strnicmp(p, "dword:", 6) == 0) {
        char *end;
        DWORD v = strtoul(p + 6, &end, 16);
        if (*end != '\0')
            return FALSE;
        *type = REG_DWORD;
        memcpy(data, &v, 4);
        *size = 4;
        return TRUE;
    }
    if (_strnicmp(p, "hex", 3) == 0) {
        long n;
        p += 3;
        *type = REG_BINARY;
        if (*p == '(') {
            char *end;
            *type = strtoul(p + 1, &end, 16);
            if (*end != ')')
                return FALSE;
            p = end + 1;
        }
        if (*p != ':')
            return FALSE;
        n = rp_hex(p + 1, data, RP_MAX_DATA);
        if (n < 0)
            return FALSE;
        *size = (DWORD)n;
        return TRUE;
    }
    return FALSE;
}

/*
 * Writes the data of a value shortly: a string, a number or the first
 * hex bytes.
 */
static void rp_show_data(DWORD type, const BYTE *data, DWORD size)
{
    DWORD i;

    if (type == REG_SZ || type == REG_EXPAND_SZ) {
        printf("\"%.*s\"", (int)(size > 0 && data[size - 1] == 0 ? size - 1 : size), (const char *)data);
    } else if (type == REG_DWORD && size == 4) {
        DWORD v;
        memcpy(&v, data, 4);
        printf("dword:%08lx (%lu)", (unsigned long)v, (unsigned long)v);
    } else {
        printf("hex(%lx):", (unsigned long)type);
        for (i = 0; i < size && i < 16; i++)
            printf("%02x%s", data[i], i + 1 < size ? "," : "");
        if (size > 16)
            printf("... (%lu bytes)", (unsigned long)size);
    }
}

/*
 * Writes one line with its mark, unless -d hides it.
 */
static void rp_mark(struct rp_run *r, char mark, int indent, const char *text)
{
    if (mark != '=')
        r->changes++;
    if (r->quiet || (r->diff_only && mark == '='))
        return;
    printf("%c %*s%s", mark, indent, "", text);
}

/*
 * Starts a section [key] or [-key]. Opens the key if it exists, and
 * makes it if -w writes.
 */
static void rp_section(struct rp_run *r, const char *name)
{
    HKEY root;
    const char *sub;
    BOOL del = name[0] == '-';
    char line[1100];

    if (r->key != NULL)
        RegCloseKey(r->key);
    r->key = NULL;
    r->key_new = FALSE;
    r->key_delete = del;
    if (del)
        name++;
    if (!rp_split_key(name, &root, &sub)) {
        fprintf(stderr, "regpreview: [%s]: unknown root key\n", name);
        r->errors++;
        r->key_delete = FALSE;
        return;
    }
    if (RegOpenKeyExA(root, sub, 0, KEY_READ | (r->write ? KEY_WRITE : 0), &r->key) != ERROR_SUCCESS)
        r->key = NULL;
    _snprintf(line, sizeof line, "[%s]\n", name);
    line[sizeof line - 1] = '\0';
    if (del) {
        rp_mark(r, r->key != NULL ? '-' : '=', 0, line);
        if (r->key != NULL) {
            RegCloseKey(r->key);
            r->key = NULL;
            /* RegDeleteKey removes a key without subkeys; a full tree needs SHDeleteKey. */
            if (r->write) {
                typedef DWORD(WINAPI * shdel_fn)(HKEY, LPCSTR);
                shdel_fn shdel = (shdel_fn)(void *)nb_proc("shlwapi.dll", "SHDeleteKeyA");
                LONG rc = shdel != NULL ? (LONG)shdel(root, sub) : RegDeleteKeyA(root, sub);
                if (rc != ERROR_SUCCESS) {
                    nb_win_error("regpreview", name, (DWORD)rc);
                    r->errors++;
                }
            }
        }
        return;
    }
    if (r->key == NULL) {
        r->key_new = TRUE;
        if (r->write) {
            LONG rc = RegCreateKeyExA(root, sub, 0, NULL, 0, KEY_READ | KEY_WRITE, NULL, &r->key, NULL);
            if (rc != ERROR_SUCCESS) {
                nb_win_error("regpreview", name, (DWORD)rc);
                r->errors++;
                r->key = NULL;
            }
        }
    }
    rp_mark(r, r->key_new ? '+' : '=', 0, line);
}

/*
 * Handles one value line "name"=data or @=data of the open section.
 */
static void rp_value(struct rp_run *r, const char *line)
{
    static BYTE data[RP_MAX_DATA], live[RP_MAX_DATA];
    struct nb_sbuf name = {NULL, 0, 0, FALSE};
    const char *p = line;
    DWORD type = 0, size = 0, ltype = 0, lsize = sizeof live;
    BOOL del, have;
    char mark;

    if (r->key_delete) {
        return;
    }
    if (*p == '@') {
        p++;
    } else if (*p == '"') {
        p = rp_string(p + 1, &name);
    } else {
        p = NULL;
    }
    if (p == NULL || *p != '=' || !rp_data(p + 1, &type, data, &size, &del)) {
        fprintf(stderr, "regpreview: cannot read the line: %s\n", line);
        r->errors++;
        nb_sb_free(&name);
        return;
    }
    have = r->key != NULL && !r->key_new &&
           RegQueryValueExA(r->key, name.len ? nb_sb_text(&name) : NULL, NULL, &ltype, live, &lsize) ==
               ERROR_SUCCESS;
    if (del)
        mark = have ? '-' : '=';
    else if (!have)
        mark = '+';
    else
        mark = (ltype == type && lsize == size && memcmp(live, data, size) == 0) ? '=' : '*';
    if (!(r->diff_only && mark == '=')) {
        rp_mark(r, mark, 4, "");
    } else if (mark != '=') {
        r->changes++;
    }
    if (!r->quiet && !(r->diff_only && mark == '=')) {
        printf("%s = ", name.len ? nb_sb_text(&name) : "(Default)");
        if (del)
            printf("(delete)");
        else
            rp_show_data(type, data, size);
        if (mark == '*') {
            printf("\n      now: ");
            rp_show_data(ltype, live, lsize);
        }
        printf("\n");
    }
    if (r->write && mark != '=' && r->key != NULL) {
        LONG rc = del ? RegDeleteValueA(r->key, name.len ? nb_sb_text(&name) : NULL)
                      : RegSetValueExA(r->key, name.len ? nb_sb_text(&name) : NULL, 0, type, data, size);
        if (rc != ERROR_SUCCESS) {
            nb_win_error("regpreview", "cannot write a value", (DWORD)rc);
            r->errors++;
        }
    }
    nb_sb_free(&name);
}

/*
 * Reads all lines of the text: joins the lines that end with "\",
 * and handles the sections and values.
 */
static void rp_walk(struct rp_run *r, const char *text)
{
    struct nb_sbuf line = {NULL, 0, 0, FALSE};
    const char *p = text;
    BOOL first = TRUE;

    while (*p != '\0') {
        const char *e = p;
        size_t n;
        while (*e != '\0' && *e != '\n')
            e++;
        n = (size_t)(e - p);
        if (n > 0 && p[n - 1] == '\r')
            n--;
        /* Leading spaces of a continued line go. */
        if (line.len > 0)
            while (n > 0 && (*p == ' ' || *p == '\t')) {
                p++;
                n--;
            }
        nb_sb_add(&line, p, n);
        p = *e == '\n' ? e + 1 : e;
        if (line.len > 0 && line.p[line.len - 1] == '\\') {
            line.p[--line.len] = '\0';
            continue;
        }
        if (first) {
            first = FALSE;
            if (strcmp(nb_sb_text(&line), "REGEDIT4") != 0 &&
                strncmp(nb_sb_text(&line), "Windows Registry Editor Version 5.00", 36) != 0) {
                fprintf(stderr, "regpreview: the file is not a .reg file\n");
                r->errors++;
                break;
            }
        } else if (line.len > 1 && line.p[0] == '[' && line.p[line.len - 1] == ']') {
            line.p[line.len - 1] = '\0';
            rp_section(r, line.p + 1);
        } else if (line.len > 0 && line.p[0] != ';') {
            rp_value(r, nb_sb_text(&line));
        }
        line.len = 0;
        if (line.p != NULL)
            line.p[0] = '\0';
    }
    if (r->key != NULL)
        RegCloseKey(r->key);
    r->key = NULL;
    nb_sb_free(&line);
}

/*
 * Entry function of the "regpreview" applet.
 */
int nb_applet_regpreview(int argc, char **argv)
{
    struct nb_getopt go;
    struct rp_run r;
    BOOL yes = FALSE;
    char *text;
    int c;

    memset(&go, 0, sizeof go);
    memset(&r, 0, sizeof r);
    while ((c = nb_getopt(argc, argv, "dwy", &go)) != -1) {
        switch (c) {
        case 'd': r.diff_only = TRUE; break;
        case 'w': r.write = TRUE; break;
        case 'y': yes = TRUE; break;
        default: go.index = argc + 1; break;
        }
    }
    if (go.index + 1 != argc || (yes && !r.write)) {
        fprintf(stderr, "Usage: regpreview [-d] FILE\n"
                        "       regpreview -w [-y] FILE\n");
        return 2;
    }
    text = rp_read(argv[go.index]);
    if (text == NULL) {
        nb_win_error("regpreview", argv[go.index], GetLastError());
        return 1;
    }
    if (r.write) {
        /* First a preview of the changes, then the question, then the write. */
        struct rp_run pre = r;
        pre.write = FALSE;
        pre.diff_only = TRUE;
        rp_walk(&pre, text);
        if (pre.errors > 0) {
            nb_free(text);
            return 1;
        }
        printf("%lu changes.\n", pre.changes);
        if (pre.changes == 0 || (!yes && !nb_confirm_yes())) {
            nb_free(text);
            return pre.changes == 0 ? 0 : 1;
        }
        /* The write run shows nothing more. */
        r.quiet = TRUE;
    }
    rp_walk(&r, text);
    nb_free(text);
    if (!r.write)
        printf("%lu changes.\n", r.changes);
    return r.errors > 0 ? 1 : 0;
}
