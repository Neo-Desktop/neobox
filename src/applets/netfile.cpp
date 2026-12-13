/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * netfile.cpp - The "netfile" applet. Shows the files that other
 * computers opened on this computer (or a remote computer) through the
 * network, and closes them.
 *
 * The functions are the same as those of PsFile.
 *
 * Usage: netfile [\\computer] [-u user] [-c] [path]
 *   \\computer  Ask this server. The default is this computer.
 *   -u user     Show only the files of this user.
 *   -c          Close the files that agree. Data that the client did
 *               not save can be lost.
 *   path        Show only files whose path starts with this text.
 *
 * The applet uses NetFileEnum and NetFileClose of netapi32.dll (NT
 * family). It needs administrator rights on the server.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbutil.h"

#define NF_MAX_PREFERRED_LENGTH ((DWORD)-1)
#define NF_ERROR_MORE_DATA 234

/* Data of FILE_INFO_3. */
struct nf_info3 {
    DWORD id;              /* File ID, for NetFileClose. */
    DWORD permissions;     /* PERM_FILE_READ (1), WRITE (2), CREATE (4). */
    DWORD locks;           /* Number of locks. */
    WCHAR *path;           /* Path on the server. */
    WCHAR *user;           /* User or computer that opened the file. */
};

typedef DWORD(WINAPI *nf_enum_fn)(LPCWSTR, LPCWSTR, LPCWSTR, DWORD, LPBYTE *, DWORD,
                                  LPDWORD, LPDWORD, PDWORD_PTR);
typedef DWORD(WINAPI *nf_close_fn)(LPCWSTR, DWORD);
typedef DWORD(WINAPI *nf_free_fn)(LPVOID);

/*
 * Writes the usage text to standard error.
 */
static void nf_usage(void)
{
    fprintf(stderr, "Usage: netfile [\\\\computer] [-u user] [-c] [path]\n"
                    "  -u user  Show only the files of this user.\n"
                    "  -c       Close the files that agree.\n");
}

/*
 * Converts ANSI text to UTF-16 in out (count characters). Returns
 * NULL if text is NULL, else out.
 */
static WCHAR *nf_wide(const char *text, WCHAR *out, int count)
{
    if (text == NULL)
        return NULL;
    if (MultiByteToWideChar(CP_ACP, 0, text, -1, out, count) == 0)
        out[0] = 0;
    return out;
}

/*
 * Writes the access of a file as text, for example "Read, Write".
 */
static void nf_access(DWORD perm, char *out)
{
    out[0] = '\0';
    if (perm & 1)
        strcat(out, "Read");
    if (perm & 2)
        strcat(out, out[0] ? ", Write" : "Write");
    if (perm & 4)
        strcat(out, out[0] ? ", Create" : "Create");
    if (out[0] == '\0')
        strcpy(out, "None");
}

/*
 * Entry function of the "netfile" applet.
 */
int nb_applet_netfile(int argc, char **argv)
{
    nf_enum_fn enm = (nf_enum_fn)(void *)nb_proc("netapi32.dll", "NetFileEnum");
    nf_close_fn cls = (nf_close_fn)(void *)nb_proc("netapi32.dll", "NetFileClose");
    nf_free_fn fre = (nf_free_fn)(void *)nb_proc("netapi32.dll", "NetApiBufferFree");
    WCHAR wserver[MAX_PATH], wuser[256], wpath[MAX_PATH];
    const char *server = NULL, *user = NULL, *path = NULL;
    struct nb_getopt st;
    BOOL close_them = FALSE;
    DWORD_PTR resume = 0;
    unsigned long shown = 0, closed = 0, failed = 0;
    DWORD rc;
    int c, i;

    memset(&st, 0, sizeof st);
    /* The computer name can come first, before the options. */
    if (argc > 1 && argv[1][0] == '\\' && argv[1][1] == '\\') {
        server = argv[1];
        st.index = 2;
    }
    while ((c = nb_getopt(argc, argv, "u:c", &st)) != -1) {
        switch (c) {
        case 'u': user = st.arg; break;
        case 'c': close_them = TRUE; break;
        default:
            nf_usage();
            return 2;
        }
    }
    for (i = st.index; i < argc; i++) {
        if (argv[i][0] == '-' || argv[i][0] == '/') {
            /* PsFile accepts "-c" after the path. */
            if (_stricmp(argv[i] + 1, "c") == 0) {
                close_them = TRUE;
                continue;
            }
            nf_usage();
            return 2;
        }
        if (path != NULL) {
            nf_usage();
            return 2;
        }
        path = argv[i];
    }
    if (enm == NULL || fre == NULL || (close_them && cls == NULL)) {
        fprintf(stderr, "netfile: this Windows does not have NetFileEnum\n");
        return 1;
    }
    nf_wide(server, wserver, MAX_PATH);
    nf_wide(user, wuser, 256);
    nf_wide(path, wpath, MAX_PATH);

    printf("Files opened remotely on %s:\n\n", server != NULL ? server : "this computer");
    do {
        BYTE *buf = NULL;
        DWORD read = 0, total = 0, k;
        rc = enm(server ? wserver : NULL, path ? wpath : NULL, user ? wuser : NULL, 3, &buf,
                 NF_MAX_PREFERRED_LENGTH, &read, &total, &resume);
        if (rc != 0 && rc != NF_ERROR_MORE_DATA) {
            if (buf != NULL)
                fre(buf);
            break;
        }
        for (k = 0; k < read; k++) {
            const struct nf_info3 *f = (const struct nf_info3 *)(void *)buf + k;
            char p[MAX_PATH * 2], u[256], access[32];
            nb_wide_to_ansi(f->path, f->path ? lstrlenW(f->path) : 0, p, sizeof p);
            nb_wide_to_ansi(f->user, f->user ? lstrlenW(f->user) : 0, u, sizeof u);
            nf_access(f->permissions, access);
            shown++;
            printf("[%lu] %s\n", (unsigned long)f->id, p);
            printf("    User:   %s\n", u);
            printf("    Locks:  %lu\n", (unsigned long)f->locks);
            printf("    Access: %s\n", access);
            if (close_them) {
                DWORD crc = cls(server ? wserver : NULL, f->id);
                if (crc == 0) {
                    printf("    Closed.\n");
                    closed++;
                } else {
                    nb_win_error("netfile", "    cannot close the file", crc);
                    failed++;
                }
            }
        }
        if (buf != NULL)
            fre(buf);
    } while (rc == NF_ERROR_MORE_DATA);

    if (rc != 0 && rc != NF_ERROR_MORE_DATA) {
        nb_win_error("netfile", "cannot list the open files", rc);
        return 1;
    }
    if (shown == 0)
        printf("%s\n", path != NULL ? "No remotely opened file agrees with the path."
                                     : "No files are opened remotely.");
    else if (close_them)
        printf("\n%lu closed, %lu failed.\n", closed, failed);
    return failed ? 1 : 0;
}
