/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * accesschk.cpp - The "accesschk" applet. Shows which accounts can read
 * and write files, directories, registry keys and services.
 *
 * The functions are the same as those of AccessChk.
 *
 * Usage: accesschk [-k | -c] [-s] [-w] [account] object
 *   -k       The object is a registry key, for example "HKLM\Software".
 *   -c       The object is a service name ("*" for all services).
 *   -s       Also examine the files and keys below the object.
 *   -w       Show only objects and entries with write access.
 *   account  Show only the access entries of this account.
 *
 * Without -k and -c, the object is a file or a directory. The applet
 * reads the access control list (DACL) of each object. "R" is read
 * access and "W" is write access (including the change of permissions
 * and owner). A "Deny" entry is shown as such. With an account, the
 * applet shows only the entries for the SID of that account; it does
 * not add the access that the groups of the account get.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbsec.h"
#include "../lib/nbutil.h"

#define AC_FILE 1    /* SE_FILE_OBJECT */
#define AC_SERVICE 2 /* SE_SERVICE */
#define AC_KEY 4     /* SE_REGISTRY_KEY */

/* Options of the applet. */
struct ac_opts {
    int type;          /* AC_FILE, AC_KEY or AC_SERVICE. */
    BOOL recurse;      /* -s */
    BOOL write_only;   /* -w */
    PSID account;      /* The SID of the account, or NULL. */
    unsigned long objects;
};

/* The start of each ACE: ACE_HEADER, ACCESS_MASK, SID. */
struct ac_ace {
    BYTE type;
    BYTE flags;
    WORD size;
    DWORD mask;
    DWORD sid_start;
};

typedef DWORD(WINAPI *ac_named_fn)(LPCSTR, int, DWORD, PSID *, PSID *, PACL *, PACL *,
                                   PSECURITY_DESCRIPTOR *);
typedef BOOL(WINAPI *ac_get_ace_fn)(PACL, DWORD, LPVOID *);
typedef BOOL(WINAPI *ac_equal_fn)(PSID, PSID);

static ac_named_fn ac_named;
static ac_get_ace_fn ac_get_ace;
static ac_equal_fn ac_equal;

/*
 * Writes the usage text to standard error.
 */
static void ac_usage(void)
{
    fprintf(stderr, "Usage: accesschk [-k | -c] [-s] [-w] [account] object\n"
                    "  -k  The object is a registry key.\n"
                    "  -c  The object is a service (\"*\" for all).\n"
                    "  -s  Also examine the files and keys below the object.\n"
                    "  -w  Show only write access.\n");
}

/*
 * Tells if an access mask gives read access (*read) and write access
 * (*write) to an object of the given type.
 */
static void ac_rights(int type, DWORD mask, BOOL *read, BOOL *write)
{
    const DWORD generic_read = 0x80000000UL, generic_write = 0x40000000UL,
                generic_all = 0x10000000UL;
    const DWORD owner_dac = 0x00080000UL | 0x00040000UL; /* WRITE_OWNER | WRITE_DAC */
    DWORD rd, wr;

    switch (type) {
    case AC_KEY:
        rd = 0x0001 | 0x0008;              /* KEY_QUERY_VALUE, KEY_ENUMERATE_SUB_KEYS */
        wr = 0x0002 | 0x0004 | 0x00010000; /* KEY_SET_VALUE, KEY_CREATE_SUB_KEY, DELETE */
        break;
    case AC_SERVICE:
        rd = 0x0001 | 0x0004; /* SERVICE_QUERY_CONFIG, SERVICE_QUERY_STATUS */
        wr = 0x0002 | 0x00010000; /* SERVICE_CHANGE_CONFIG, DELETE */
        break;
    default:
        rd = 0x0001;                       /* FILE_READ_DATA */
        wr = 0x0002 | 0x0004 | 0x00010000; /* FILE_WRITE_DATA, FILE_APPEND_DATA, DELETE */
        break;
    }
    *read = (mask & (rd | generic_read | generic_all)) != 0;
    *write = (mask & (wr | owner_dac | generic_write | generic_all)) != 0;
}

/*
 * Changes a registry key with a short or long root ("HKLM\Software" or
 * "HKEY_LOCAL_MACHINE\Software") to the form of GetNamedSecurityInfo
 * ("MACHINE\Software"). Returns FALSE if the root is not known.
 */
static BOOL ac_key_name(const char *key, char *out, size_t size)
{
    static const struct {
        const char *a, *b, *name;
    } roots[] = {
        {"HKLM", "HKEY_LOCAL_MACHINE", "MACHINE"},
        {"HKCU", "HKEY_CURRENT_USER", "CURRENT_USER"},
        {"HKCR", "HKEY_CLASSES_ROOT", "CLASSES_ROOT"},
        {"HKU", "HKEY_USERS", "USERS"},
    };
    size_t i, n = strcspn(key, "\\");
    for (i = 0; i < sizeof roots / sizeof roots[0]; i++) {
        if ((strlen(roots[i].a) == n && _strnicmp(key, roots[i].a, n) == 0) ||
            (strlen(roots[i].b) == n && _strnicmp(key, roots[i].b, n) == 0)) {
            if (strlen(roots[i].name) + strlen(key + n) + 1 > size)
                return FALSE;
            sprintf(out, "%s%s", roots[i].name, key + n);
            return TRUE;
        }
    }
    return FALSE;
}

/*
 * Shows the access entries of one object. name is the name for
 * GetNamedSecurityInfo; shown is the name to show.
 */
static void ac_object(struct ac_opts *o, const char *name, const char *shown)
{
    PACL dacl = NULL;
    PSECURITY_DESCRIPTOR sd = NULL;
    DWORD rc, i;
    BOOL header = FALSE;

    rc = ac_named(name, o->type, DACL_SECURITY_INFORMATION, NULL, NULL, &dacl, NULL, &sd);
    if (rc != ERROR_SUCCESS) {
        char text[1100];
        lstrcpynA(text, shown, 1024);
        strcat(text, ": cannot read the permissions");
        nb_win_error("accesschk", text, rc);
        return;
    }
    o->objects++;
    if (dacl == NULL) {
        /* No DACL: everyone has all access. */
        if (o->account != NULL)
            printf("RW %s\n", shown);
        else
            printf("%s\n  RW Everyone (no access control list)\n", shown);
        LocalFree(sd);
        return;
    }
    for (i = 0; i < dacl->AceCount; i++) {
        struct ac_ace *ace = NULL;
        PSID sid;
        BOOL rd, wr;
        char who[512];
        if (!ac_get_ace(dacl, i, (LPVOID *)&ace) || ace == NULL)
            continue;
        if (ace->type > 1 || (ace->flags & 0x08 /* INHERIT_ONLY_ACE */))
            continue;
        sid = (PSID)&ace->sid_start;
        if (o->account != NULL && !ac_equal(sid, o->account))
            continue;
        ac_rights(o->type, ace->mask, &rd, &wr);
        if (!rd && !wr)
            continue;
        if (o->write_only && !wr)
            continue;
        if (o->account != NULL) {
            printf("%s%s%s %s\n", ace->type == 1 ? "Deny " : "", rd ? "R" : " ", wr ? "W" : " ",
                   shown);
            continue;
        }
        if (!nb_sid_to_name(NULL, sid, who, sizeof who))
            nb_sid_to_string(sid, who, sizeof who);
        if (!header) {
            printf("%s\n", shown);
            header = TRUE;
        }
        printf("  %s%s%s %s\n", ace->type == 1 ? "Deny " : "", rd ? "R" : " ", wr ? "W" : " ",
               who);
    }
    LocalFree(sd);
}

/*
 * Shows a directory and, with -s, the files and directories below it.
 * depth limits the recursion.
 */
static void ac_files(struct ac_opts *o, const char *path, int depth)
{
    char pattern[MAX_PATH + 4], child[MAX_PATH * 2];
    WIN32_FIND_DATAA fd;
    HANDLE f;
    DWORD attr = GetFileAttributesA(path);

    ac_object(o, path, path);
    if (!o->recurse || attr == INVALID_FILE_ATTRIBUTES || !(attr & FILE_ATTRIBUTE_DIRECTORY) ||
        (attr & FILE_ATTRIBUTE_REPARSE_POINT) || depth > 64)
        return;
    if (strlen(path) + 3 > MAX_PATH)
        return;
    sprintf(pattern, "%s%s*", path, path[strlen(path) - 1] == '\\' ? "" : "\\");
    f = FindFirstFileA(pattern, &fd);
    if (f == INVALID_HANDLE_VALUE)
        return;
    do {
        if (strcmp(fd.cFileName, ".") == 0 || strcmp(fd.cFileName, "..") == 0)
            continue;
        if (strlen(path) + strlen(fd.cFileName) + 2 >= MAX_PATH)
            continue;
        sprintf(child, "%s%s%s", path, path[strlen(path) - 1] == '\\' ? "" : "\\", fd.cFileName);
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
            ac_files(o, child, depth + 1);
        else
            ac_object(o, child, child);
    } while (FindNextFileA(f, &fd));
    FindClose(f);
}

/*
 * Opens a registry key that is in GetNamedSecurityInfo form
 * ("MACHINE\Software") for enumeration. Returns NULL on error.
 */
static HKEY ac_open_key(const char *name)
{
    static const struct {
        const char *root;
        HKEY key;
    } roots[] = {
        {"MACHINE", HKEY_LOCAL_MACHINE},
        {"CURRENT_USER", HKEY_CURRENT_USER},
        {"CLASSES_ROOT", HKEY_CLASSES_ROOT},
        {"USERS", HKEY_USERS},
    };
    size_t i, n = strcspn(name, "\\");
    HKEY k;
    for (i = 0; i < sizeof roots / sizeof roots[0]; i++) {
        if (strlen(roots[i].root) == n && _strnicmp(name, roots[i].root, n) == 0) {
            const char *sub = name[n] == '\\' ? name + n + 1 : "";
            if (RegOpenKeyExA(roots[i].key, sub, 0, KEY_ENUMERATE_SUB_KEYS, &k) == ERROR_SUCCESS)
                return k;
            return NULL;
        }
    }
    return NULL;
}

/*
 * Shows a registry key and, with -s, the keys below it. name is in
 * GetNamedSecurityInfo form; shown is the name to show.
 */
static void ac_keys(struct ac_opts *o, const char *name, const char *shown, int depth)
{
    HKEY k;
    DWORD i;
    char sub[256];

    ac_object(o, name, shown);
    if (!o->recurse || depth > 64 || (k = ac_open_key(name)) == NULL)
        return;
    for (i = 0;; i++) {
        DWORD len = sizeof sub;
        char cname[1024], cshown[1024];
        LONG rc = RegEnumKeyExA(k, i, sub, &len, NULL, NULL, NULL, NULL);
        if (rc == ERROR_NO_MORE_ITEMS)
            break;
        if (rc != ERROR_SUCCESS)
            continue;
        if (strlen(name) + len + 2 > sizeof cname || strlen(shown) + len + 2 > sizeof cshown)
            continue;
        sprintf(cname, "%s\\%s", name, sub);
        sprintf(cshown, "%s\\%s", shown, sub);
        ac_keys(o, cname, cshown, depth + 1);
    }
    RegCloseKey(k);
}

/*
 * Shows all services (name is "*") or one service.
 */
static void ac_services(struct ac_opts *o, const char *name)
{
    HKEY k;
    DWORD i;
    char sub[256];

    if (strcmp(name, "*") != 0) {
        ac_object(o, name, name);
        return;
    }
    /* The services are the subkeys of the Services key that have a
     * Type value below 0x100 (not a driver: 1, 2, 8; services: 0x10+). */
    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, "SYSTEM\\CurrentControlSet\\Services", 0, KEY_READ,
                      &k) != ERROR_SUCCESS)
        return;
    for (i = 0;; i++) {
        DWORD len = sizeof sub, type = 0, tlen = sizeof type;
        HKEY sk;
        LONG rc = RegEnumKeyExA(k, i, sub, &len, NULL, NULL, NULL, NULL);
        if (rc == ERROR_NO_MORE_ITEMS)
            break;
        if (rc != ERROR_SUCCESS)
            continue;
        if (RegOpenKeyExA(k, sub, 0, KEY_QUERY_VALUE, &sk) != ERROR_SUCCESS)
            continue;
        if (RegQueryValueExA(sk, "Type", NULL, NULL, (BYTE *)&type, &tlen) != ERROR_SUCCESS)
            type = 0;
        RegCloseKey(sk);
        if (type & 0x30) /* SERVICE_WIN32 */
            ac_object(o, sub, sub);
    }
    RegCloseKey(k);
}

/*
 * Entry function of the "accesschk" applet.
 */
int nb_applet_accesschk(int argc, char **argv)
{
    struct ac_opts o;
    struct nb_getopt st;
    const char *object;
    int c;

    memset(&o, 0, sizeof o);
    memset(&st, 0, sizeof st);
    o.type = AC_FILE;
    while ((c = nb_getopt(argc, argv, "kcsw", &st)) != -1) {
        switch (c) {
        case 'k': o.type = AC_KEY; break;
        case 'c': o.type = AC_SERVICE; break;
        case 's': o.recurse = TRUE; break;
        case 'w': o.write_only = TRUE; break;
        default:
            ac_usage();
            return 2;
        }
    }
    if (argc - st.index < 1 || argc - st.index > 2) {
        ac_usage();
        return 2;
    }
    ac_named = (ac_named_fn)(void *)nb_proc("advapi32.dll", "GetNamedSecurityInfoA");
    ac_get_ace = (ac_get_ace_fn)(void *)nb_proc("advapi32.dll", "GetAce");
    ac_equal = (ac_equal_fn)(void *)nb_proc("advapi32.dll", "EqualSid");
    if (ac_named == NULL || ac_get_ace == NULL || ac_equal == NULL) {
        fprintf(stderr, "accesschk: this Windows has no access control lists\n");
        return 1;
    }
    if (argc - st.index == 2) {
        const char *account = argv[st.index];
        o.account = account[0] == 'S' && account[1] == '-' ? nb_string_to_sid(account)
                                                           : nb_name_to_sid(NULL, account, NULL, 0);
        if (o.account == NULL) {
            fprintf(stderr, "accesschk: %s: the account is not known\n", account);
            return 1;
        }
    }
    object = argv[argc - 1];
    if (o.type == AC_KEY) {
        char name[1024];
        if (!ac_key_name(object, name, sizeof name)) {
            fprintf(stderr, "accesschk: %s: the key does not start with HKLM, HKCU, HKCR or HKU\n",
                    object);
            nb_free(o.account);
            return 1;
        }
        ac_keys(&o, name, object, 0);
    } else if (o.type == AC_SERVICE) {
        ac_services(&o, object);
    } else {
        ac_files(&o, object, 0);
    }
    nb_free(o.account);
    if (o.objects == 0) {
        fprintf(stderr, "accesschk: no object was found\n");
        return 1;
    }
    return 0;
}
