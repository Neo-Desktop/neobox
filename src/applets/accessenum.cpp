/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * accessenum.cpp - The "accessenum" applet. Shows the folders or the
 * registry keys whose permissions are not the same as the permissions
 * of their parent.
 *
 * The functions are the same as those of AccessEnum.
 *
 * Usage: accessenum [-k] [-f] [-c] [-d depth] path
 *   -k  path is a registry key, for example "HKLM\Software".
 *   -f  Also examine the files (folders only).
 *   -c  Write CSV.
 *   -d  Examine only this number of levels below path. The default is
 *       no limit.
 *
 * For each object, the applet makes three lists from the access
 * control list: the accounts with read access, the accounts with write
 * access and the accounts with a deny entry. The applet shows the start
 * object, and each object with lists that are not the same as those of
 * its parent.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbsec.h"
#include "../lib/nbutil.h"

#define AE_FILE 1 /* SE_FILE_OBJECT */
#define AE_KEY 4  /* SE_REGISTRY_KEY */
#define AE_LIST 1024

/* The three account lists of one object. */
struct ae_perm {
    char read[AE_LIST];
    char write[AE_LIST];
    char deny[AE_LIST];
};

/* The start of each ACE: ACE_HEADER, ACCESS_MASK, SID. */
struct ae_ace {
    BYTE type;
    BYTE flags;
    WORD size;
    DWORD mask;
    DWORD sid_start;
};

typedef DWORD(WINAPI *ae_named_fn)(LPCSTR, int, DWORD, PSID *, PSID *, PACL *, PACL *,
                                   PSECURITY_DESCRIPTOR *);
typedef BOOL(WINAPI *ae_get_ace_fn)(PACL, DWORD, LPVOID *);

/* The functions and the options of one run. */
struct ae_state {
    ae_named_fn named;
    ae_get_ace_fn get_ace;
    int type;
    BOOL files, csv;
    unsigned long max_depth;
    unsigned long shown, errors;
};

/*
 * Adds name to the list "a, b, c" in list (AE_LIST bytes), if the list
 * does not have it.
 */
static void ae_add(char *list, const char *name)
{
    size_t n = strlen(list), k = strlen(name);
    const char *p = list;

    while ((p = strstr(p, name)) != NULL) {
        BOOL start = p == list || (p >= list + 2 && p[-2] == ',' && p[-1] == ' ');
        BOOL end = p[k] == '\0' || p[k] == ',';
        if (start && end)
            return;
        p += k;
    }
    if (n + k + 3 >= AE_LIST)
        return;
    if (n > 0) {
        memcpy(list + n, ", ", 2);
        n += 2;
    }
    memcpy(list + n, name, k + 1);
}

/*
 * Reads the access control list of the object name and makes the three
 * lists in *p. Returns FALSE if the applet cannot read the permissions.
 */
static BOOL ae_read(struct ae_state *st, const char *name, struct ae_perm *p)
{
    const DWORD generic_read = 0x80000000UL, generic_write = 0x40000000UL,
                generic_all = 0x10000000UL, owner_dac = 0x000C0000UL;
    DWORD rd = st->type == AE_KEY ? 0x0001 | 0x0008 : 0x0001;
    DWORD wr = st->type == AE_KEY ? 0x0002 | 0x0004 | 0x00010000 : 0x0002 | 0x0004 | 0x00010000;
    PACL dacl = NULL;
    PSECURITY_DESCRIPTOR sd = NULL;
    DWORD rc, i;

    memset(p, 0, sizeof *p);
    rc = st->named(name, st->type, DACL_SECURITY_INFORMATION, NULL, NULL, &dacl, NULL, &sd);
    if (rc != ERROR_SUCCESS) {
        SetLastError(rc);
        return FALSE;
    }
    if (dacl == NULL) {
        lstrcpyA(p->read, "Everyone");
        lstrcpyA(p->write, "Everyone");
    } else {
        for (i = 0; i < dacl->AceCount; i++) {
            struct ae_ace *ace = NULL;
            char who[256];
            BOOL r, w;
            if (!st->get_ace(dacl, i, (LPVOID *)&ace) || ace == NULL)
                continue;
            if (ace->type > 1 || (ace->flags & 0x08 /* INHERIT_ONLY_ACE */) != 0)
                continue;
            r = (ace->mask & (rd | generic_read | generic_all)) != 0;
            w = (ace->mask & (wr | owner_dac | generic_write | generic_all)) != 0;
            if (!r && !w)
                continue;
            if (!nb_sid_to_name(NULL, (PSID)&ace->sid_start, who, sizeof who))
                nb_sid_to_string((PSID)&ace->sid_start, who, sizeof who);
            if (ace->type == 1)
                ae_add(p->deny, who);
            else {
                if (r)
                    ae_add(p->read, who);
                if (w)
                    ae_add(p->write, who);
            }
        }
    }
    LocalFree(sd);
    return TRUE;
}

/*
 * Writes a CSV field: in quotes, with each quote doubled.
 */
static void ae_csv(const char *text, BOOL last)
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
 * Writes the lists of one object.
 */
static void ae_show(struct ae_state *st, const char *shown, const struct ae_perm *p)
{
    if (st->csv) {
        ae_csv(shown, FALSE);
        ae_csv(p->read, FALSE);
        ae_csv(p->write, FALSE);
        ae_csv(p->deny, TRUE);
    } else {
        printf("%s\n    Read:  %s\n    Write: %s\n", shown, p->read, p->write);
        if (p->deny[0] != '\0')
            printf("    Deny:  %s\n", p->deny);
    }
    st->shown++;
}

/*
 * Returns TRUE if two sets of lists are the same.
 */
static BOOL ae_same(const struct ae_perm *a, const struct ae_perm *b)
{
    return strcmp(a->read, b->read) == 0 && strcmp(a->write, b->write) == 0 &&
           strcmp(a->deny, b->deny) == 0;
}

/*
 * Examines the children of the folder path. parent has the lists of
 * the folder. depth is the level of the children.
 */
static void ae_folder(struct ae_state *st, const char *path, const struct ae_perm *parent,
                      unsigned long depth)
{
    char pattern[MAX_PATH], child[MAX_PATH];
    WIN32_FIND_DATAA fd;
    HANDLE f;

    if (st->max_depth != 0 && depth > st->max_depth)
        return;
    if (snprintf(pattern, sizeof pattern, "%s\\*", path) >= (int)sizeof pattern)
        return;
    f = FindFirstFileA(pattern, &fd);
    if (f == INVALID_HANDLE_VALUE)
        return;
    do {
        struct ae_perm *p;
        BOOL dir = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        if (lstrcmpA(fd.cFileName, ".") == 0 || lstrcmpA(fd.cFileName, "..") == 0)
            continue;
        if ((!dir && !st->files) ||
            snprintf(child, sizeof child, "%s\\%s", path, fd.cFileName) >= (int)sizeof child)
            continue;
        p = (struct ae_perm *)nb_alloc(sizeof *p);
        if (p == NULL)
            break;
        if (!ae_read(st, child, p)) {
            st->errors++;
        } else {
            if (!ae_same(p, parent))
                ae_show(st, child, p);
            if (dir && (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) == 0)
                ae_folder(st, child, p, depth + 1);
        }
        nb_free(p);
    } while (FindNextFileA(f, &fd));
    FindClose(f);
}

/*
 * Examines the subkeys of the key hk. name is the key in the form of
 * GetNamedSecurityInfo ("MACHINE\Software"). shown is the key for the
 * output. parent has the lists of the key.
 */
static void ae_key(struct ae_state *st, HKEY hk, const char *name, const char *shown,
                   const struct ae_perm *parent, unsigned long depth)
{
    DWORD i;

    if (st->max_depth != 0 && depth > st->max_depth)
        return;
    for (i = 0;; i++) {
        char sub[256], cname[1024], cshown[1024];
        DWORD len = sizeof sub;
        struct ae_perm *p;
        HKEY sk;
        LONG rc = RegEnumKeyExA(hk, i, sub, &len, NULL, NULL, NULL, NULL);
        if (rc == ERROR_NO_MORE_ITEMS || (rc != ERROR_SUCCESS && rc != ERROR_MORE_DATA))
            break;
        if (rc != ERROR_SUCCESS ||
            snprintf(cname, sizeof cname, "%s\\%s", name, sub) >= (int)sizeof cname ||
            snprintf(cshown, sizeof cshown, "%s\\%s", shown, sub) >= (int)sizeof cshown)
            continue;
        p = (struct ae_perm *)nb_alloc(sizeof *p);
        if (p == NULL)
            break;
        if (!ae_read(st, cname, p)) {
            st->errors++;
        } else {
            if (!ae_same(p, parent))
                ae_show(st, cshown, p);
            if (RegOpenKeyExA(hk, sub, 0, KEY_READ, &sk) == ERROR_SUCCESS) {
                ae_key(st, sk, cname, cshown, p, depth + 1);
                RegCloseKey(sk);
            }
        }
        nb_free(p);
    }
}

/*
 * Changes a key with a short or long root ("HKLM\Software") into the
 * form of GetNamedSecurityInfo ("MACHINE\Software") and opens it.
 * Returns NULL if the root is not known or if the function cannot open the key.
 */
static HKEY ae_open_key(const char *key, char *name, size_t size)
{
    static const struct {
        const char *a, *b, *name;
        HKEY root;
    } roots[] = {
        {"HKLM", "HKEY_LOCAL_MACHINE", "MACHINE", HKEY_LOCAL_MACHINE},
        {"HKCU", "HKEY_CURRENT_USER", "CURRENT_USER", HKEY_CURRENT_USER},
        {"HKCR", "HKEY_CLASSES_ROOT", "CLASSES_ROOT", HKEY_CLASSES_ROOT},
        {"HKU", "HKEY_USERS", "USERS", HKEY_USERS},
    };
    size_t i, n = strcspn(key, "\\");

    for (i = 0; i < sizeof roots / sizeof roots[0]; i++) {
        HKEY hk;
        const char *rest = key[n] == '\\' ? key + n + 1 : key + n;
        if (!((strlen(roots[i].a) == n && _strnicmp(key, roots[i].a, n) == 0) ||
              (strlen(roots[i].b) == n && _strnicmp(key, roots[i].b, n) == 0)))
            continue;
        if (snprintf(name, size, "%s%s", roots[i].name, key + n) >= (int)size)
            return NULL;
        if (RegOpenKeyExA(roots[i].root, rest, 0, KEY_READ, &hk) != ERROR_SUCCESS)
            return NULL;
        return hk;
    }
    return NULL;
}

/*
 * Entry function of the "accessenum" applet.
 */
int nb_applet_accessenum(int argc, char **argv)
{
    struct ae_state st;
    struct ae_perm *top;
    struct nb_getopt go;
    char path[MAX_PATH * 2], name[1024];
    BOOL bad = FALSE;
    size_t n;
    int c;

    memset(&st, 0, sizeof st);
    memset(&go, 0, sizeof go);
    st.type = AE_FILE;
    while ((c = nb_getopt(argc, argv, "kfcd:", &go)) != -1) {
        switch (c) {
        case 'k': st.type = AE_KEY; break;
        case 'f': st.files = TRUE; break;
        case 'c': st.csv = TRUE; break;
        case 'd': bad |= !nb_parse_ulong(go.arg, &st.max_depth); break;
        default: bad = TRUE; break;
        }
    }
    if (bad || go.index != argc - 1) {
        fprintf(stderr, "Usage: accessenum [-k] [-f] [-c] [-d depth] path\n"
                        "  -k  path is a registry key, for example HKLM\\Software.\n"
                        "  -f  Also examine the files.\n"
                        "  -c  Write CSV.\n"
                        "  -d  Examine only this number of levels below path.\n");
        return 2;
    }
    st.named = (ae_named_fn)(void *)nb_proc("advapi32.dll", "GetNamedSecurityInfoA");
    st.get_ace = (ae_get_ace_fn)(void *)nb_proc("advapi32.dll", "GetAce");
    if (st.named == NULL || st.get_ace == NULL || nb_is_win9x()) {
        fprintf(stderr, "accessenum: this version of Windows has no permissions\n");
        return 1;
    }
    lstrcpynA(path, argv[go.index], sizeof path);
    n = strlen(path);
    while (n > 3 && (path[n - 1] == '\\' || path[n - 1] == '/'))
        path[--n] = '\0';
    top = (struct ae_perm *)nb_alloc(sizeof *top);
    if (top == NULL)
        return 1;
    if (st.csv)
        printf("\"Path\",\"Read\",\"Write\",\"Deny\"\n");
    if (st.type == AE_KEY) {
        HKEY hk = ae_open_key(path, name, sizeof name);
        if (hk == NULL || !ae_read(&st, name, top)) {
            fprintf(stderr, "accessenum: cannot open the key %s\n", path);
            if (hk != NULL)
                RegCloseKey(hk);
            nb_free(top);
            return 1;
        }
        ae_show(&st, path, top);
        ae_key(&st, hk, name, path, top, 1);
        RegCloseKey(hk);
    } else {
        if (!ae_read(&st, path, top)) {
            nb_win_error("accessenum", path, GetLastError());
            nb_free(top);
            return 1;
        }
        ae_show(&st, path, top);
        ae_folder(&st, path, top, 1);
    }
    nb_free(top);
    if (!st.csv)
        printf("\n%lu objects shown, %lu could not be read\n", st.shown, st.errors);
    return 0;
}
