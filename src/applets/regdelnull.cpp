/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * regdelnull.cpp - The "regdelnull" applet. Finds and deletes registry
 * keys with a NUL character in the name.
 *
 * The functions are the same as those of RegDelNull.
 *
 * Usage: regdelnull [-s] [-d] key
 *   -s  Also search the subkeys.
 *   -d  Delete each key that the applet finds, with its subkeys.
 *
 * The Win32 registry functions and Registry Editor cannot open a key
 * with a NUL character in the name. Malware can use such keys to hide
 * data. The applet uses the native functions of ntdll.dll, which accept
 * these names. In the output, "*" shows the place of each NUL.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbsec.h"
#include "../lib/nbutil.h"

#define RD_KEY_READ 0x20019
#define RD_DELETE 0x00010000
#define RD_CASE_INSENSITIVE 0x0040
#define RD_NAME_MAX 512

/* UNICODE_STRING. */
struct rd_ustr {
    USHORT length;
    USHORT max_length;
    WCHAR *buffer;
};

/* OBJECT_ATTRIBUTES. */
struct rd_attr {
    ULONG length;
    HANDLE root;
    struct rd_ustr *name;
    ULONG attributes;
    void *security;
    void *qos;
};

typedef LONG(WINAPI *rd_open_fn)(HANDLE *, ACCESS_MASK, struct rd_attr *);
typedef LONG(WINAPI *rd_enum_fn)(HANDLE, ULONG, ULONG, void *, ULONG, ULONG *);
typedef LONG(WINAPI *rd_delete_fn)(HANDLE);
typedef LONG(WINAPI *rd_close_fn)(HANDLE);

/* The functions and the options of one run. */
struct rd_state {
    rd_open_fn open;
    rd_enum_fn enumerate;
    rd_delete_fn del;
    rd_close_fn close;
    BOOL recurse, remove;
    unsigned long found, deleted, failed;
};

/*
 * Opens the key with the counted name (len characters) under root.
 * root is NULL for a full native path. Returns NULL on failure.
 */
static HANDLE rd_open(const struct rd_state *st, HANDLE root, const WCHAR *name, USHORT len,
                      ACCESS_MASK access)
{
    struct rd_ustr us;
    struct rd_attr oa;
    HANDLE h = NULL;

    us.buffer = (WCHAR *)name;
    us.length = (USHORT)(len * 2);
    us.max_length = us.length;
    memset(&oa, 0, sizeof oa);
    oa.length = sizeof oa;
    oa.root = root;
    oa.name = &us;
    oa.attributes = RD_CASE_INSENSITIVE;
    if (st->open(&h, access, &oa) < 0)
        return NULL;
    return h;
}

/*
 * Writes a counted key name as ANSI text into out (size bytes). Each
 * NUL character shows as "*".
 */
static void rd_show_name(const WCHAR *name, USHORT len, char *out, int size)
{
    WCHAR tmp[RD_NAME_MAX];
    USHORT i;

    if (len >= RD_NAME_MAX)
        len = RD_NAME_MAX - 1;
    for (i = 0; i < len; i++)
        tmp[i] = name[i] == 0 ? L'*' : name[i];
    nb_wide_to_ansi(tmp, len, out, size);
}

/*
 * Deletes the open key h and all its subkeys. Returns TRUE on success.
 */
static BOOL rd_delete_tree(const struct rd_state *st, HANDLE h)
{
    union {
        BYTE raw[16 + RD_NAME_MAX * 2];
        struct {
            LARGE_INTEGER time;
            ULONG title;
            ULONG length;
            WCHAR name[RD_NAME_MAX];
        } info;
    } buf;
    ULONG got;

    /* Delete the first subkey until no subkey stays. */
    while (st->enumerate(h, 0, 0 /* KeyBasicInformation */, &buf, sizeof buf, &got) >= 0) {
        HANDLE sub = rd_open(st, h, buf.info.name, (USHORT)(buf.info.length / 2),
                             RD_KEY_READ | RD_DELETE);
        BOOL ok;
        if (sub == NULL)
            return FALSE;
        ok = rd_delete_tree(st, sub);
        st->close(sub);
        if (!ok)
            return FALSE;
    }
    return st->del(h) >= 0;
}

/*
 * Searches the subkeys of the open key h. path is the name of the key
 * for the output.
 */
static void rd_walk(struct rd_state *st, HANDLE h, const char *path)
{
    union {
        BYTE raw[16 + RD_NAME_MAX * 2];
        struct {
            LARGE_INTEGER time;
            ULONG title;
            ULONG length;
            WCHAR name[RD_NAME_MAX];
        } info;
    } buf;
    ULONG index = 0, got;

    while (st->enumerate(h, index, 0, &buf, sizeof buf, &got) >= 0) {
        USHORT len = (USHORT)(buf.info.length / 2), i;
        char shown[RD_NAME_MAX * 2], full[2048];
        BOOL has_nul = FALSE;
        HANDLE sub;
        index++;
        if (len >= RD_NAME_MAX)
            continue;
        for (i = 0; i < len; i++)
            if (buf.info.name[i] == 0)
                has_nul = TRUE;
        rd_show_name(buf.info.name, len, shown, sizeof shown);
        snprintf(full, sizeof full, "%s\\%s", path, shown);
        if (has_nul) {
            st->found++;
            printf("%s\n", full);
            if (st->remove) {
                sub = rd_open(st, h, buf.info.name, len, RD_KEY_READ | RD_DELETE);
                if (sub != NULL && rd_delete_tree(st, sub)) {
                    printf("    Deleted.\n");
                    st->deleted++;
                    /* The next key now has this index. */
                    index--;
                } else {
                    printf("    Cannot delete the key.\n");
                    st->failed++;
                }
                if (sub != NULL)
                    st->close(sub);
                continue;
            }
        }
        if (!st->recurse)
            continue;
        sub = rd_open(st, h, buf.info.name, len, RD_KEY_READ);
        if (sub == NULL)
            continue;
        rd_walk(st, sub, full);
        st->close(sub);
    }
}

/*
 * Converts a Win32 key path, for example "HKCU\Software", into a native
 * path, for example "\Registry\User\S-1-5-21-...\Software". Returns
 * FALSE if the root name is not known.
 */
static BOOL rd_native(const char *path, char *out, size_t size)
{
    static const struct {
        const char *name;
        const char *native;
    } roots[] = {
        {"HKLM", "\\Registry\\Machine"},
        {"HKEY_LOCAL_MACHINE", "\\Registry\\Machine"},
        {"HKU", "\\Registry\\User"},
        {"HKEY_USERS", "\\Registry\\User"},
        {"HKCR", "\\Registry\\Machine\\Software\\Classes"},
        {"HKEY_CLASSES_ROOT", "\\Registry\\Machine\\Software\\Classes"},
        {"HKCU", NULL},
        {"HKEY_CURRENT_USER", NULL},
    };
    size_t i;

    for (i = 0; i < sizeof roots / sizeof roots[0]; i++) {
        size_t n = strlen(roots[i].name);
        const char *rest;
        if (CompareStringA(LOCALE_SYSTEM_DEFAULT, NORM_IGNORECASE, path, (int)n, roots[i].name,
                           (int)n) != CSTR_EQUAL ||
            (path[n] != '\0' && path[n] != '\\'))
            continue;
        rest = path + n;
        if (roots[i].native != NULL) {
            snprintf(out, size, "%s%s", roots[i].native, rest);
        } else {
            /* HKCU is \Registry\User\<SID of the user>. */
            BYTE user[256];
            char sid[128];
            DWORD got = 0;
            HANDLE tok;
            if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &tok))
                return FALSE;
            if (!GetTokenInformation(tok, TokenUser, user, sizeof user, &got) ||
                !nb_sid_to_string(((TOKEN_USER *)user)->User.Sid, sid, sizeof sid)) {
                CloseHandle(tok);
                return FALSE;
            }
            CloseHandle(tok);
            snprintf(out, size, "\\Registry\\User\\%s%s", sid, rest);
        }
        out[size - 1] = '\0';
        n = strlen(out);
        while (n > 1 && out[n - 1] == '\\')
            out[--n] = '\0';
        return TRUE;
    }
    return FALSE;
}

/*
 * Entry function of the "regdelnull" applet.
 */
int nb_applet_regdelnull(int argc, char **argv)
{
    struct rd_state st;
    struct nb_getopt go;
    char native[1024], path[1024];
    WCHAR wnative[1024];
    BOOL bad = FALSE;
    HANDLE h;
    int c, n;

    memset(&st, 0, sizeof st);
    memset(&go, 0, sizeof go);
    while ((c = nb_getopt(argc, argv, "sd", &go)) != -1) {
        switch (c) {
        case 's': st.recurse = TRUE; break;
        case 'd': st.remove = TRUE; break;
        default: bad = TRUE; break;
        }
    }
    if (bad || go.index != argc - 1) {
        fprintf(stderr, "Usage: regdelnull [-s] [-d] key\n"
                        "  -s  Also search the subkeys.\n"
                        "  -d  Delete each key that the applet finds.\n");
        return 2;
    }
    st.open = (rd_open_fn)(void *)nb_proc("ntdll.dll", "NtOpenKey");
    st.enumerate = (rd_enum_fn)(void *)nb_proc("ntdll.dll", "NtEnumerateKey");
    st.del = (rd_delete_fn)(void *)nb_proc("ntdll.dll", "NtDeleteKey");
    st.close = (rd_close_fn)(void *)nb_proc("ntdll.dll", "NtClose");
    if (st.open == NULL || st.enumerate == NULL || st.del == NULL || st.close == NULL) {
        fprintf(stderr, "regdelnull: this version of Windows has no native registry "
                        "functions\n");
        return 1;
    }
    if (!rd_native(argv[go.index], native, sizeof native)) {
        fprintf(stderr, "regdelnull: \"%s\" does not start with a root key, for example HKLM\n",
                argv[go.index]);
        return 1;
    }
    n = MultiByteToWideChar(CP_ACP, 0, native, -1, wnative, 1024);
    h = n > 1 ? rd_open(&st, NULL, wnative, (USHORT)(n - 1), RD_KEY_READ) : NULL;
    if (h == NULL) {
        fprintf(stderr, "regdelnull: cannot open %s\n", argv[go.index]);
        return 1;
    }
    lstrcpynA(path, argv[go.index], sizeof path);
    n = lstrlenA(path);
    while (n > 0 && path[n - 1] == '\\')
        path[--n] = '\0';
    rd_walk(&st, h, path);
    st.close(h);
    printf("\n%lu keys with a NUL in the name", st.found);
    if (st.remove)
        printf(", %lu deleted", st.deleted);
    printf(".\n");
    return st.failed > 0 ? 1 : 0;
}
