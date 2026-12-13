/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * efsdump.cpp - The "efsdump" applet. Shows the users and the recovery
 * agents that can decrypt EFS-encrypted files.
 *
 * The functions are the same as those of EFSDump.
 *
 * Usage: efsdump [-s] [-q] file ...
 *   -s  Also do the files in the subdirectories.
 *   -q  Do not show files that are not encrypted.
 *
 * A file name can contain "*" and "?". The data comes from
 * QueryUsersOnEncryptedFile and QueryRecoveryAgentsOnEncryptedFile
 * (Windows 2000 and later).
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbsec.h"
#include "../lib/nbutil.h"

/* ENCRYPTION_CERTIFICATE_HASH. */
struct ef_hash {
    DWORD size;
    PSID sid;
    void *hash;
    WCHAR *display;
};

/* ENCRYPTION_CERTIFICATE_HASH_LIST. */
struct ef_list {
    DWORD count;
    struct ef_hash **items;
};

typedef DWORD(WINAPI *ef_query_fn)(const WCHAR *, struct ef_list **);
typedef void(WINAPI *ef_free_fn)(struct ef_list *);

/* The functions and the options of one run. */
struct ef_state {
    ef_query_fn users, agents;
    ef_free_fn free_list;
    BOOL recurse, quiet;
    unsigned long encrypted, failed;
};

/*
 * Writes the entries of one certificate hash list under a title.
 */
static void ef_show_list(const char *title, const struct ef_list *l)
{
    DWORD i;

    printf("  %s:\n", title);
    for (i = 0; i < l->count; i++) {
        const struct ef_hash *h = l->items[i];
        char name[512] = "", info[512] = "";
        if (h->sid != NULL && !nb_sid_to_name(NULL, h->sid, name, sizeof name))
            nb_sid_to_string(h->sid, name, sizeof name);
        if (h->display != NULL)
            nb_wide_to_ansi(h->display, lstrlenW(h->display), info, sizeof info);
        if (name[0] == '\0')
            lstrcpyA(name, "(unknown account)");
        printf("    %s%s%s\n", name, info[0] != '\0' ? ": " : "", info);
    }
}

/*
 * Shows the users and the recovery agents of one file. single is TRUE
 * if the user named the file; then the applet writes a note if the
 * file is not encrypted.
 */
static void ef_file(struct ef_state *st, const char *path, BOOL single)
{
    WCHAR wpath[MAX_PATH];
    struct ef_list *users = NULL, *agents = NULL;
    DWORD attr = GetFileAttributesA(path), rc;

    if (attr == INVALID_FILE_ATTRIBUTES) {
        nb_win_error("efsdump", path, GetLastError());
        st->failed++;
        return;
    }
    if ((attr & FILE_ATTRIBUTE_ENCRYPTED) == 0) {
        if (single || !st->quiet)
            printf("%s: not encrypted\n", path);
        return;
    }
    MultiByteToWideChar(CP_ACP, 0, path, -1, wpath, MAX_PATH);
    rc = st->users(wpath, &users);
    if (rc != ERROR_SUCCESS) {
        nb_win_error("efsdump", path, rc);
        st->failed++;
        return;
    }
    st->encrypted++;
    printf("%s:\n", path);
    ef_show_list("Users who can decrypt", users);
    st->free_list(users);
    if (st->agents(wpath, &agents) == ERROR_SUCCESS && agents != NULL) {
        ef_show_list("Recovery agents", agents);
        st->free_list(agents);
    }
}

/*
 * Does the files that match pattern (a full path that can have "*" or
 * "?" in the last part). With -s, also does the same pattern in each
 * subdirectory.
 */
static void ef_pattern(struct ef_state *st, const char *pattern)
{
    char dir[MAX_PATH], path[MAX_PATH];
    const char *mask = nb_base_name(pattern);
    size_t dlen = (size_t)(mask - pattern);
    WIN32_FIND_DATAA fd;
    HANDLE f;

    if (dlen >= sizeof dir)
        return;
    memcpy(dir, pattern, dlen);
    dir[dlen] = '\0';
    f = FindFirstFileA(pattern, &fd);
    if (f != INVALID_HANDLE_VALUE) {
        do {
            if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0)
                continue;
            if (snprintf(path, sizeof path, "%s%s", dir, fd.cFileName) >= (int)sizeof path)
                continue;
            ef_file(st, path, FALSE);
        } while (FindNextFileA(f, &fd));
        FindClose(f);
    }
    if (!st->recurse || snprintf(path, sizeof path, "%s*", dir) >= (int)sizeof path)
        return;
    f = FindFirstFileA(path, &fd);
    if (f == INVALID_HANDLE_VALUE)
        return;
    do {
        char sub[MAX_PATH];
        if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0 ||
            (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0 ||
            lstrcmpA(fd.cFileName, ".") == 0 || lstrcmpA(fd.cFileName, "..") == 0)
            continue;
        if (snprintf(sub, sizeof sub, "%s%s\\%s", dir, fd.cFileName, mask) >= (int)sizeof sub)
            continue;
        ef_pattern(st, sub);
    } while (FindNextFileA(f, &fd));
    FindClose(f);
}

/*
 * Entry function of the "efsdump" applet.
 */
int nb_applet_efsdump(int argc, char **argv)
{
    struct ef_state st;
    struct nb_getopt go;
    BOOL bad = FALSE;
    int c, i;

    memset(&st, 0, sizeof st);
    memset(&go, 0, sizeof go);
    while ((c = nb_getopt(argc, argv, "sq", &go)) != -1) {
        switch (c) {
        case 's': st.recurse = TRUE; break;
        case 'q': st.quiet = TRUE; break;
        default: bad = TRUE; break;
        }
    }
    if (bad || go.index >= argc) {
        fprintf(stderr, "Usage: efsdump [-s] [-q] file ...\n"
                        "  -s  Also do the files in the subdirectories.\n"
                        "  -q  Do not show files that are not encrypted.\n");
        return 2;
    }
    st.users = (ef_query_fn)(void *)nb_proc("advapi32.dll", "QueryUsersOnEncryptedFile");
    st.agents = (ef_query_fn)(void *)nb_proc("advapi32.dll", "QueryRecoveryAgentsOnEncryptedFile");
    st.free_list =
        (ef_free_fn)(void *)nb_proc("advapi32.dll", "FreeEncryptionCertificateHashList");
    if (st.users == NULL || st.agents == NULL || st.free_list == NULL) {
        fprintf(stderr, "efsdump: this version of Windows has no EFS functions\n");
        return 1;
    }
    for (i = go.index; i < argc; i++) {
        char full[MAX_PATH];
        char *part;
        if (GetFullPathNameA(argv[i], sizeof full, full, &part) == 0) {
            nb_win_error("efsdump", argv[i], GetLastError());
            st.failed++;
            continue;
        }
        if (strpbrk(nb_base_name(full), "*?") != NULL || st.recurse)
            ef_pattern(&st, full);
        else
            ef_file(&st, full, TRUE);
    }
    return st.failed > 0 ? 1 : 0;
}
