/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * movefile.cpp - The "movefile" applet. Moves or deletes files at the
 * next start of Windows, and shows the operations that wait.
 *
 * The functions are the same as those of MoveFile and PendMoves.
 *
 * Usage: movefile source target    Move the file at the next start.
 *        movefile -d source        Delete the file at the next start.
 *        movefile -l               Show the operations that wait.
 *
 * On the NT family, the applet uses MoveFileEx with
 * MOVEFILE_DELAY_UNTIL_REBOOT. The operations are in the registry
 * value PendingFileRenameOperations. On Windows 9x, the applet writes
 * the [rename] section of WININIT.INI. That file needs short (8.3)
 * names, thus the applet converts the names.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbutil.h"

#ifndef MOVEFILE_DELAY_UNTIL_REBOOT
#define MOVEFILE_DELAY_UNTIL_REBOOT 0x4
#endif
#ifndef MOVEFILE_REPLACE_EXISTING
#define MOVEFILE_REPLACE_EXISTING 0x1
#endif

#define MF_SM_KEY "SYSTEM\\CurrentControlSet\\Control\\Session Manager"

/*
 * Writes the usage text to standard error.
 */
static void mf_usage(void)
{
    fprintf(stderr, "Usage: movefile source target   Move the file at the next start.\n"
                    "       movefile -d source       Delete the file at the next start.\n"
                    "       movefile -l              Show the operations that wait.\n");
}

/*
 * Removes the "\??\" prefix that the NT names in the registry have.
 */
static const char *mf_strip(const char *name)
{
    if (strncmp(name, "\\??\\", 4) == 0)
        return name + 4;
    return name;
}

/*
 * Writes the operations of one registry value. Returns the number of
 * operations.
 */
static unsigned long mf_list_value(HKEY key, const char *value)
{
    DWORD type, size = 0;
    unsigned long count = 0;
    char *data, *p, *end;

    if (RegQueryValueExA(key, value, NULL, &type, NULL, &size) != ERROR_SUCCESS ||
        type != REG_MULTI_SZ || size == 0)
        return 0;
    data = (char *)nb_alloc(size + 2);
    if (data == NULL)
        return 0;
    if (RegQueryValueExA(key, value, NULL, &type, (BYTE *)data, &size) != ERROR_SUCCESS) {
        nb_free(data);
        return 0;
    }
    /* The data is pairs of strings: the source, then the target. */
    p = data;
    end = data + size;
    while (p < end && *p != '\0') {
        const char *src = p;
        const char *dst;
        p += strlen(p) + 1;
        if (p >= end)
            break;
        dst = p;
        p += strlen(p) + 1;
        printf("Source: %s", mf_strip(src));
        if (GetFileAttributesA(mf_strip(src)) == INVALID_FILE_ATTRIBUTES)
            printf("  (not found now)");
        if (*dst == '\0') {
            printf("\nTarget: DELETE\n\n");
        } else {
            /* A "!" in front of the target lets Windows replace it. */
            BOOL replace = *dst == '!';
            printf("\nTarget: %s%s\n\n", mf_strip(dst + (replace ? 1 : 0)),
                   replace ? "  (replace)" : "");
        }
        count++;
    }
    nb_free(data);
    return count;
}

/*
 * Returns the full path of WININIT.INI in buf (size bytes).
 */
static void mf_wininit_path(char *buf, UINT size)
{
    UINT n = GetWindowsDirectoryA(buf, size - 14);
    if (n == 0 || n >= size - 14)
        buf[0] = '\0';
    else if (buf[n - 1] != '\\')
        strcat(buf, "\\");
    strcat(buf, "WININIT.INI");
}

/*
 * Writes the operations that wait for the next start of Windows.
 * Returns the exit code.
 */
static int mf_list(void)
{
    unsigned long count = 0;

    if (nb_is_win9x()) {
        char ini[MAX_PATH], *data, *p;
        DWORD got;

        mf_wininit_path(ini, sizeof ini);
        data = (char *)nb_alloc(32768);
        if (data == NULL)
            return 1;
        got = GetPrivateProfileSectionA("rename", data, 32768, ini);
        for (p = data; p < data + got && *p != '\0'; p += strlen(p) + 1) {
            /* Each line is "target=source". "NUL" as target deletes. */
            char *eq = strchr(p, '=');
            if (eq == NULL)
                continue;
            *eq = '\0';
            printf("Source: %s\nTarget: %s\n\n", eq + 1,
                   lstrcmpiA(p, "NUL") == 0 ? "DELETE" : p);
            count++;
        }
        nb_free(data);
    } else {
        HKEY key;
        FILETIME ft;
        char when[32];

        if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, MF_SM_KEY, 0, KEY_READ, &key) !=
            ERROR_SUCCESS) {
            nb_win_error("movefile", "cannot open the Session Manager key", GetLastError());
            return 1;
        }
        count += mf_list_value(key, "PendingFileRenameOperations");
        count += mf_list_value(key, "PendingFileRenameOperations2");
        if (RegQueryInfoKeyA(key, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL,
                             NULL, &ft) == ERROR_SUCCESS) {
            nb_format_filetime(&ft, when);
            printf("Time of the last change to the key: %s\n", when);
        }
        RegCloseKey(key);
    }
    if (count == 0)
        printf("No operations wait for the next start of Windows.\n");
    return 0;
}

/*
 * Converts a path to its short (8.3) form for WININIT.INI. If the file
 * does not exist, converts only its directory. Returns FALSE if the
 * result is too long.
 */
static BOOL mf_short_path(const char *path, char *out, DWORD size)
{
    char full[MAX_PATH], dir[MAX_PATH];
    char *part;
    DWORD n = GetFullPathNameA(path, sizeof full, full, &part);

    if (n == 0 || n >= sizeof full)
        return FALSE;
    n = GetShortPathNameA(full, out, size);
    if (n != 0 && n < size)
        return TRUE;
    /* The file is not there: convert its directory, keep the name. */
    if (part == NULL || part == full)
        return FALSE;
    memcpy(dir, full, (size_t)(part - full));
    dir[part - full] = '\0';
    n = GetShortPathNameA(dir, out, size);
    if (n == 0 || n + strlen(part) >= size)
        return FALSE;
    strcat(out, part);
    return TRUE;
}

/*
 * Adds the line "key=value" to the [rename] section of WININIT.INI.
 * The applet cannot use WritePrivateProfileString: the section can
 * have the same key ("NUL") on many lines. Returns TRUE on success.
 */
static BOOL mf_wininit_add(const char *key, const char *value)
{
    char ini[MAX_PATH], line[MAX_PATH * 2 + 4];
    char *old = NULL, *out, *sect;
    DWORD size = 0, got = 0, done;
    HANDLE h;
    BOOL ok;

    mf_wininit_path(ini, sizeof ini);
    sprintf(line, "%s=%s\r\n", key, value);
    h = CreateFileA(ini, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_ALWAYS,
                    FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE)
        return FALSE;
    size = GetFileSize(h, NULL);
    if (size == INVALID_FILE_SIZE || size > 1024 * 1024) {
        CloseHandle(h);
        SetLastError(ERROR_FILE_TOO_LARGE);
        return FALSE;
    }
    old = (char *)nb_alloc(size + 1);
    out = (char *)nb_alloc(size + strlen(line) + 16);
    if (old == NULL || out == NULL ||
        (size > 0 && (!ReadFile(h, old, size, &got, NULL) || got != size))) {
        nb_free(old);
        nb_free(out);
        CloseHandle(h);
        return FALSE;
    }
    old[size] = '\0';
    /* Find the line after the "[rename]" header. */
    sect = old;
    while (sect != NULL) {
        if (strncmp(sect, "[rename]", 8) == 0 || strncmp(sect, "[Rename]", 8) == 0 ||
            strncmp(sect, "[RENAME]", 8) == 0)
            break;
        sect = strchr(sect, '\n');
        if (sect != NULL)
            sect++;
    }
    if (sect == NULL) {
        /* No section: add it at the end. */
        strcpy(out, old);
        if (size > 0 && old[size - 1] != '\n')
            strcat(out, "\r\n");
        strcat(out, "[rename]\r\n");
        strcat(out, line);
    } else {
        char *after = strchr(sect, '\n');
        size_t head = after != NULL ? (size_t)(after + 1 - old) : size;
        memcpy(out, old, head);
        out[head] = '\0';
        if (after == NULL)
            strcat(out, "\r\n");
        strcat(out, line);
        strcat(out, old + head);
    }
    SetFilePointer(h, 0, NULL, FILE_BEGIN);
    ok = WriteFile(h, out, (DWORD)strlen(out), &done, NULL) && SetEndOfFile(h);
    CloseHandle(h);
    nb_free(old);
    nb_free(out);
    return ok;
}

/*
 * Schedules one operation. target is NULL to delete. Returns the exit
 * code.
 */
static int mf_schedule(const char *source, const char *target)
{
    if (nb_is_win9x()) {
        char s[MAX_PATH], t[MAX_PATH];
        if (GetFileAttributesA(source) == INVALID_FILE_ATTRIBUTES) {
            nb_win_error("movefile", source, GetLastError());
            return 1;
        }
        if (!mf_short_path(source, s, sizeof s) ||
            (target != NULL && !mf_short_path(target, t, sizeof t))) {
            fprintf(stderr, "movefile: cannot make a short name\n");
            return 1;
        }
        if (!mf_wininit_add(target != NULL ? t : "NUL", s)) {
            nb_win_error("movefile", "cannot write WININIT.INI", GetLastError());
            return 1;
        }
    } else {
        typedef BOOL(WINAPI * move_ex_fn)(LPCSTR, LPCSTR, DWORD);
        move_ex_fn move_ex = (move_ex_fn)(void *)nb_proc("kernel32.dll", "MoveFileExA");
        char s[MAX_PATH], t[MAX_PATH];
        char *part;

        if (move_ex == NULL || GetFullPathNameA(source, sizeof s, s, &part) == 0 ||
            (target != NULL && GetFullPathNameA(target, sizeof t, t, &part) == 0)) {
            nb_win_error("movefile", source, GetLastError());
            return 1;
        }
        if (!move_ex(s, target != NULL ? t : NULL,
                     MOVEFILE_DELAY_UNTIL_REBOOT |
                         (target != NULL ? MOVEFILE_REPLACE_EXISTING : 0))) {
            nb_win_error("movefile", s, GetLastError());
            return 1;
        }
    }
    if (target != NULL)
        printf("Move of %s to %s is set for the next start of Windows.\n", source,
               target);
    else
        printf("Deletion of %s is set for the next start of Windows.\n", source);
    return 0;
}

/*
 * Entry function of the "movefile" applet.
 */
int nb_applet_movefile(int argc, char **argv)
{
    struct nb_getopt st;
    BOOL del = FALSE, list = FALSE;
    int c, nargs;

    memset(&st, 0, sizeof st);
    while ((c = nb_getopt(argc, argv, "dl", &st)) != -1) {
        switch (c) {
        case 'd': del = TRUE; break;
        case 'l': list = TRUE; break;
        default:
            mf_usage();
            return 2;
        }
    }
    nargs = argc - st.index;
    if (list && nargs == 0 && !del)
        return mf_list();
    if (del && nargs == 1)
        return mf_schedule(argv[st.index], NULL);
    if (!del && !list && nargs == 2)
        return mf_schedule(argv[st.index],
                           argv[st.index + 1][0] != '\0' ? argv[st.index + 1] : NULL);
    mf_usage();
    return 2;
}
