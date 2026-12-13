/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * regjump.cpp - The "regjump" applet. Opens Registry Editor at a key.
 *
 * The functions are the same as those of RegJump.
 *
 * Usage: regjump [-c] [-p] key
 *   -c   Read the key from the clipboard.
 *   -p   Set the key and write it, but do not start Registry Editor.
 *   key  For example "HKLM\Software\Microsoft" or
 *        "HKEY_CURRENT_USER\Control Panel". The short root names HKLM,
 *        HKCU, HKCR, HKU and HKCC are accepted.
 *
 * Registry Editor opens at the key in its "LastKey" value. If Registry
 * Editor is open, the applet closes it first, because it reads this
 * value only when it starts. Registry Editor of Windows 95 to 98 does
 * not have "LastKey"; there it opens at its last position.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbutil.h"

#define RJ_LASTKEY_PATH "Software\\Microsoft\\Windows\\CurrentVersion\\Applets\\Regedit"

/* A short root name and its full name. */
static const struct {
    const char *abbr;
    const char *full;
} rj_roots[] = {
    {"HKLM", "HKEY_LOCAL_MACHINE"},  {"HKCU", "HKEY_CURRENT_USER"},
    {"HKCR", "HKEY_CLASSES_ROOT"},   {"HKU", "HKEY_USERS"},
    {"HKCC", "HKEY_CURRENT_CONFIG"}, {"HKDD", "HKEY_DYN_DATA"},
};

/*
 * Writes the usage text to standard error.
 */
static void rj_usage(void)
{
    fprintf(stderr, "Usage: regjump [-c] [-p] key\n"
                    "  -c  Read the key from the clipboard.\n"
                    "  -p  Set the key, but do not start Registry Editor.\n");
}

/*
 * Changes key to its full form: the full root name, no "Computer\"
 * prefix, no ":" after the root, and no backslash at the end. Returns
 * FALSE if the key has no known root.
 */
static BOOL rj_normalize(const char *key, char *out, size_t size)
{
    char buf[1024];
    char *rest;
    size_t i, n;

    lstrcpynA(buf, key, sizeof buf);
    /* Remove spaces and quotes at the two ends. */
    rest = buf;
    while (*rest == ' ' || *rest == '"')
        rest++;
    n = strlen(rest);
    while (n > 0 && (rest[n - 1] == ' ' || rest[n - 1] == '"' || rest[n - 1] == '\\' ||
                     rest[n - 1] == '\r' || rest[n - 1] == '\n'))
        rest[--n] = '\0';
    /* "Computer\HKEY_..." (Windows 10 address bar) and "My Computer\". */
    if (_strnicmp(rest, "Computer\\", 9) == 0)
        rest += 9;
    else if (_strnicmp(rest, "My Computer\\", 12) == 0)
        rest += 12;
    n = strcspn(rest, "\\:");
    for (i = 0; i < sizeof rj_roots / sizeof rj_roots[0]; i++) {
        const char *full = rj_roots[i].full;
        if ((strlen(rj_roots[i].abbr) == n && _strnicmp(rest, rj_roots[i].abbr, n) == 0) ||
            (strlen(full) == n && _strnicmp(rest, full, n) == 0)) {
            const char *tail = rest + n;
            if (*tail == ':')
                tail++;
            if (strlen(full) + strlen(tail) + 1 > size)
                return FALSE;
            sprintf(out, "%s%s%s", full, *tail && *tail != '\\' ? "\\" : "", tail);
            return TRUE;
        }
    }
    return FALSE;
}

/*
 * Reads the text of the clipboard into out. Returns FALSE if the
 * clipboard has no text.
 */
static BOOL rj_clipboard(char *out, size_t size)
{
    HANDLE data;
    const char *text;
    BOOL ok = FALSE;

    if (!OpenClipboard(NULL))
        return FALSE;
    data = GetClipboardData(CF_TEXT);
    if (data != NULL && (text = (const char *)GlobalLock(data)) != NULL) {
        lstrcpynA(out, text, (int)size);
        GlobalUnlock(data);
        ok = TRUE;
    }
    CloseClipboard();
    return ok;
}

/*
 * Entry function of the "regjump" applet.
 */
int nb_applet_regjump(int argc, char **argv)
{
    struct nb_getopt st;
    BOOL clip = FALSE, no_start = FALSE;
    char key[1024], full[1100], last[1200];
    HKEY hk;
    HWND regedit;
    int c;

    memset(&st, 0, sizeof st);
    while ((c = nb_getopt(argc, argv, "cp", &st)) != -1) {
        if (c == 'c') {
            clip = TRUE;
        } else if (c == 'p') {
            no_start = TRUE;
        } else {
            rj_usage();
            return 2;
        }
    }
    if (clip) {
        if (st.index < argc || !rj_clipboard(key, sizeof key)) {
            fprintf(stderr, "regjump: the clipboard has no text\n");
            return 1;
        }
    } else {
        int i;
        if (st.index >= argc) {
            rj_usage();
            return 2;
        }
        /* A key with spaces can come as more than one argument. */
        key[0] = '\0';
        for (i = st.index; i < argc; i++) {
            if (strlen(key) + strlen(argv[i]) + 2 > sizeof key)
                break;
            if (i > st.index)
                strcat(key, " ");
            strcat(key, argv[i]);
        }
    }
    if (!rj_normalize(key, full, sizeof full)) {
        fprintf(stderr, "regjump: %s: the key does not start with a registry root\n", key);
        return 1;
    }

    /* Windows 10 and later write "Computer\", XP to 8.1 "My Computer\"
     * (in the language of Windows). Windows 7 and later accept both. */
    sprintf(last, "%s\\%s", nb_nt_at_least(10, 0) ? "Computer" : "My Computer", full);
    if (RegCreateKeyExA(HKEY_CURRENT_USER, RJ_LASTKEY_PATH, 0, NULL, 0, KEY_SET_VALUE, NULL, &hk,
                        NULL) != ERROR_SUCCESS) {
        fprintf(stderr, "regjump: cannot write the LastKey value\n");
        return 1;
    }
    RegSetValueExA(hk, "LastKey", 0, REG_SZ, (const BYTE *)last, (DWORD)strlen(last) + 1);
    RegCloseKey(hk);

    printf("%s\n", full);
    if (no_start)
        return 0;
    regedit = FindWindowA("RegEdit_RegEdit", NULL);
    if (regedit != NULL) {
        DWORD i;
        PostMessageA(regedit, WM_CLOSE, 0, 0);
        for (i = 0; i < 50 && IsWindow(regedit); i++)
            Sleep(100);
    }
    if (WinExec("regedit.exe", SW_SHOWNORMAL) <= 31) {
        nb_win_error("regjump", "cannot start Registry Editor", GetLastError());
        return 1;
    }
    return 0;
}
