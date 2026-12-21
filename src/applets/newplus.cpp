/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * newplus.cpp - The "newplus" applet. Makes new files and folders from
 * your own templates, as New+ of PowerToys does.
 *
 * Usage: newplus list
 *        newplus new [-d folder] TEMPLATE
 *        newplus add PATH
 *        newplus menu FOLDER
 *        newplus -r | -u
 *
 * The templates are the files and folders in the Templates folder of
 * the neobox settings (newplus list shows it). "new" copies a template
 * into the folder (the current folder is the default). In the names
 * of the copy, $YYYY, $YY, $MM, $DD, $hh, $mm and $ss become the date
 * and time, and $PARENT the name of the target folder. A name that
 * exists gets " (2)", " (3)" and so on.
 *
 * "add" copies a file or folder into the templates. "menu" shows the
 * templates in a popup menu and makes the selection in the folder.
 * -r adds "New+ (neobox)" to the Explorer menu of folders; -u removes
 * it.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbresident.h"
#include "../lib/nbscreen.h"
#include "../lib/nbutil.h"

#define NP_VERB "neobox.newplus"
#define NP_MAX_MENU 64

/*
 * Writes the path of the Templates folder into buf and makes it.
 */
static void np_dir(char *buf, size_t size)
{
    nb_config_path("Templates", buf, size);
    CreateDirectoryA(buf, NULL);
}

/*
 * Copies name into out (size bytes) and replaces the date, time and
 * $PARENT variables.
 */
static void np_expand(const char *name, const char *parent, char *out, size_t size)
{
    SYSTEMTIME t;
    size_t n = 0;

    GetLocalTime(&t);
    while (*name != '\0' && n + 1 < size) {
        char val[MAX_PATH];
        size_t used = 0;
        val[0] = '\0';
        if (strncmp(name, "$YYYY", 5) == 0) {
            wsprintfA(val, "%04u", t.wYear);
            used = 5;
        } else if (strncmp(name, "$YY", 3) == 0) {
            wsprintfA(val, "%02u", t.wYear % 100);
            used = 3;
        } else if (strncmp(name, "$MM", 3) == 0) {
            wsprintfA(val, "%02u", t.wMonth);
            used = 3;
        } else if (strncmp(name, "$DD", 3) == 0) {
            wsprintfA(val, "%02u", t.wDay);
            used = 3;
        } else if (strncmp(name, "$hh", 3) == 0) {
            wsprintfA(val, "%02u", t.wHour);
            used = 3;
        } else if (strncmp(name, "$mm", 3) == 0) {
            wsprintfA(val, "%02u", t.wMinute);
            used = 3;
        } else if (strncmp(name, "$ss", 3) == 0) {
            wsprintfA(val, "%02u", t.wSecond);
            used = 3;
        } else if (strncmp(name, "$PARENT", 7) == 0) {
            lstrcpynA(val, nb_base_name(parent), sizeof val);
            used = 7;
        }
        if (used > 0) {
            size_t k;
            for (k = 0; val[k] != '\0' && n + 1 < size; k++)
                out[n++] = val[k];
            name += used;
        } else {
            out[n++] = *name++;
        }
    }
    out[n] = '\0';
}

/*
 * Makes a free path in dir for the name: "name", else "name (2)" and so
 * on, before the extension of a file.
 */
static void np_free_path(const char *dir, const char *name, BOOL is_dir, char *out, size_t size)
{
    const char *dot = is_dir ? NULL : strrchr(name, '.');
    int i;

    _snprintf(out, size, "%s\\%s", dir, name);
    out[size - 1] = '\0';
    for (i = 2; GetFileAttributesA(out) != INVALID_FILE_ATTRIBUTES && i < 1000; i++) {
        if (dot != NULL && dot != name)
            _snprintf(out, size, "%s\\%.*s (%d)%s", dir, (int)(dot - name), name, i, dot);
        else
            _snprintf(out, size, "%s\\%s (%d)", dir, name, i);
        out[size - 1] = '\0';
    }
}

/*
 * Copies the file or folder src into the folder dir with the name
 * expansion. top is the folder of the first call, for $PARENT. Writes
 * the path of the copy into made. Returns NO_ERROR or an error code.
 */
static DWORD np_copy(const char *src, const char *dir, const char *top, char *made, size_t size)
{
    char name[MAX_PATH], dst[MAX_PATH];
    DWORD attr = GetFileAttributesA(src);
    WIN32_FIND_DATAA fd;
    HANDLE h;
    DWORD err = NO_ERROR;

    if (attr == INVALID_FILE_ATTRIBUTES)
        return GetLastError();
    np_expand(nb_base_name(src), top, name, sizeof name);
    np_free_path(dir, name, (attr & FILE_ATTRIBUTE_DIRECTORY) != 0, dst, sizeof dst);
    if (made != NULL)
        lstrcpynA(made, dst, (int)size);
    if (!(attr & FILE_ATTRIBUTE_DIRECTORY))
        return CopyFileA(src, dst, TRUE) ? NO_ERROR : GetLastError();
    if (!CreateDirectoryA(dst, NULL))
        return GetLastError();
    _snprintf(name, sizeof name, "%s\\*", src);
    name[sizeof name - 1] = '\0';
    h = FindFirstFileA(name, &fd);
    if (h == INVALID_HANDLE_VALUE)
        return NO_ERROR;
    do {
        char child[MAX_PATH];
        if (strcmp(fd.cFileName, ".") == 0 || strcmp(fd.cFileName, "..") == 0)
            continue;
        _snprintf(child, sizeof child, "%s\\%s", src, fd.cFileName);
        child[sizeof child - 1] = '\0';
        err = np_copy(child, dst, top, NULL, 0);
    } while (err == NO_ERROR && FindNextFileA(h, &fd));
    FindClose(h);
    return err;
}

/*
 * Fills names with the template names (up to max). Returns the number.
 */
static int np_templates(char names[][MAX_PATH], int max)
{
    char dir[MAX_PATH], pattern[MAX_PATH];
    WIN32_FIND_DATAA fd;
    HANDLE h;
    int n = 0;

    np_dir(dir, sizeof dir);
    _snprintf(pattern, sizeof pattern, "%s\\*", dir);
    pattern[sizeof pattern - 1] = '\0';
    h = FindFirstFileA(pattern, &fd);
    if (h == INVALID_HANDLE_VALUE)
        return 0;
    do {
        if (fd.cFileName[0] != '.' && n < max)
            lstrcpynA(names[n++], fd.cFileName, MAX_PATH);
    } while (FindNextFileA(h, &fd));
    FindClose(h);
    return n;
}

/*
 * Makes a copy of the template name in the folder dir. Returns 0, or 1
 * on failure.
 */
static int np_new(const char *name, const char *dir)
{
    char tdir[MAX_PATH], src[MAX_PATH], full[MAX_PATH], made[MAX_PATH];
    DWORD err;

    np_dir(tdir, sizeof tdir);
    _snprintf(src, sizeof src, "%s\\%s", tdir, name);
    src[sizeof src - 1] = '\0';
    if (strchr(name, '\\') != NULL || strchr(name, '/') != NULL ||
        GetFileAttributesA(src) == INVALID_FILE_ATTRIBUTES) {
        fprintf(stderr, "newplus: there is no template \"%s\" (\"newplus list\" shows them)\n",
                name);
        return 1;
    }
    if (GetFullPathNameA(dir, sizeof full, full, NULL) == 0)
        lstrcpynA(full, dir, sizeof full);
    err = np_copy(src, full, full, made, sizeof made);
    if (err != NO_ERROR) {
        nb_win_error("newplus", made, err);
        return 1;
    }
    printf("%s\n", made);
    return 0;
}

/*
 * Returns the registry root of the Explorer menu: the classes of the
 * user on Windows 2000 and later, else HKEY_CLASSES_ROOT.
 */
static HKEY np_root(char *prefix, size_t size)
{
    if (nb_nt_at_least(5, 0)) {
        lstrcpynA(prefix, "Software\\Classes\\", (int)size);
        return HKEY_CURRENT_USER;
    }
    prefix[0] = '\0';
    return HKEY_CLASSES_ROOT;
}

/*
 * Adds (add TRUE) or removes the Explorer menu items. Returns the
 * exit code.
 */
static int np_register(BOOL add)
{
    static const char *const types[] = {"Directory\\shell", "Directory\\Background\\shell"};
    static const char *const args[] = {"%1", "%V"};
    char prefix[32], key[256], exe[MAX_PATH], cmd[MAX_PATH + 64];
    HKEY root = np_root(prefix, sizeof prefix), k;
    int i;
    LONG rc = ERROR_SUCCESS;

    GetModuleFileNameA(NULL, exe, sizeof exe);
    for (i = 0; i < 2; i++) {
        _snprintf(key, sizeof key, "%s%s\\" NP_VERB, prefix, types[i]);
        key[sizeof key - 1] = '\0';
        if (!add) {
            char sub[300];
            _snprintf(sub, sizeof sub, "%s\\command", key);
            sub[sizeof sub - 1] = '\0';
            RegDeleteKeyA(root, sub);
            RegDeleteKeyA(root, key);
            continue;
        }
        rc = RegCreateKeyExA(root, key, 0, NULL, 0, KEY_SET_VALUE, NULL, &k, NULL);
        if (rc != ERROR_SUCCESS)
            break;
        RegSetValueExA(k, NULL, 0, REG_SZ, (const BYTE *)"New+ (neobox)", 14);
        RegCloseKey(k);
        lstrcatA(key, "\\command");
        rc = RegCreateKeyExA(root, key, 0, NULL, 0, KEY_SET_VALUE, NULL, &k, NULL);
        if (rc != ERROR_SUCCESS)
            break;
        _snprintf(cmd, sizeof cmd, "\"%s\" newplus menu \"%s\"", exe, args[i]);
        cmd[sizeof cmd - 1] = '\0';
        rc = RegSetValueExA(k, NULL, 0, REG_SZ, (const BYTE *)cmd, (DWORD)strlen(cmd) + 1);
        RegCloseKey(k);
        if (rc != ERROR_SUCCESS)
            break;
    }
    if (rc != ERROR_SUCCESS) {
        nb_win_error("newplus", "cannot change the Explorer menu", (DWORD)rc);
        return 1;
    }
    printf("%s the Explorer menu item \"New+ (neobox)\".\n", add ? "Added" : "Removed");
    return 0;
}

/*
 * Shows the templates in a popup menu and makes the selection in the
 * folder dir. Returns the exit code.
 */
static int np_menu(const char *dir)
{
    static char names[NP_MAX_MENU][MAX_PATH];
    struct nb_menu_item items[NP_MAX_MENU];
    int i, n = np_templates(names, NP_MAX_MENU);
    HWND wnd;
    MSG msg;
    UINT chosen = 0;

    if (n == 0) {
        MessageBoxA(NULL, "There are no templates. Use \"neobox newplus add PATH\".", "New+",
                    MB_OK | MB_ICONINFORMATION);
        return 1;
    }
    for (i = 0; i < n; i++) {
        items[i].id = (UINT)(i + 1);
        items[i].text = names[i];
    }
    wnd = CreateWindowA("STATIC", "neobox newplus", WS_POPUP, 0, 0, 0, 0, NULL, NULL,
                        GetModuleHandleA(NULL), NULL);
    if (wnd == NULL)
        return 1;
    nb_tray_menu(wnd, items, n);
    /* The menu posts WM_COMMAND to the window; read it from the queue. */
    while (PeekMessageA(&msg, wnd, 0, 0, PM_REMOVE))
        if (msg.message == WM_COMMAND)
            chosen = LOWORD(msg.wParam);
    DestroyWindow(wnd);
    if (chosen < 1 || chosen > (UINT)n)
        return 0;
    return np_new(names[chosen - 1], dir);
}

/*
 * Writes the usage text and returns 2.
 */
static int np_usage(void)
{
    fprintf(stderr, "Usage: newplus list\n"
                    "       newplus new [-d folder] TEMPLATE\n"
                    "       newplus add PATH\n"
                    "       newplus menu FOLDER\n"
                    "       newplus -r | -u\n");
    return 2;
}

/*
 * Entry function of the "newplus" applet.
 */
int nb_applet_newplus(int argc, char **argv)
{
    static char names[256][MAX_PATH];
    char dir[MAX_PATH];
    const char *cmd;
    int i, n;

    if (argc != 2 && argc != 3 && argc != 5)
        return np_usage();
    cmd = argv[1];
    if (argc == 2 && strcmp(cmd, "-r") == 0)
        return np_register(TRUE);
    if (argc == 2 && strcmp(cmd, "-u") == 0)
        return np_register(FALSE);
    if (argc == 2 && strcmp(cmd, "list") == 0) {
        np_dir(dir, sizeof dir);
        n = np_templates(names, 256);
        printf("Templates in %s:\n", dir);
        for (i = 0; i < n; i++)
            printf("    %s\n", names[i]);
        if (n == 0)
            printf("    (none: use \"newplus add PATH\")\n");
        return 0;
    }
    if (argc == 3 && strcmp(cmd, "new") == 0)
        return np_new(argv[2], ".");
    if (argc == 5 && strcmp(cmd, "new") == 0 && strcmp(argv[2], "-d") == 0)
        return np_new(argv[4], argv[3]);
    if (argc == 3 && strcmp(cmd, "menu") == 0)
        return np_menu(argv[2]);
    if (argc == 3 && strcmp(cmd, "add") == 0) {
        char made[MAX_PATH], tdir[MAX_PATH];
        DWORD err, attr = GetFileAttributesA(argv[2]);
        if (attr == INVALID_FILE_ATTRIBUTES) {
            nb_win_error("newplus", argv[2], GetLastError());
            return 1;
        }
        np_dir(tdir, sizeof tdir);
        /* The template keeps its name: no variables expand here. */
        np_free_path(tdir, nb_base_name(argv[2]), (attr & FILE_ATTRIBUTE_DIRECTORY) != 0, made,
                     sizeof made);
        if (attr & FILE_ATTRIBUTE_DIRECTORY) {
            SHFILEOPSTRUCTA op;
            char from[MAX_PATH + 1], to[MAX_PATH + 1];
            memset(&op, 0, sizeof op);
            memset(from, 0, sizeof from);
            memset(to, 0, sizeof to);
            GetFullPathNameA(argv[2], MAX_PATH, from, NULL);
            lstrcpynA(to, made, MAX_PATH);
            op.wFunc = FO_COPY;
            op.pFrom = from;
            op.pTo = to;
            op.fFlags = FOF_NOCONFIRMATION | FOF_NOCONFIRMMKDIR | FOF_SILENT | FOF_NOERRORUI;
            err = SHFileOperationA(&op) == 0 ? NO_ERROR : ERROR_WRITE_FAULT;
        } else {
            err = CopyFileA(argv[2], made, TRUE) ? NO_ERROR : GetLastError();
        }
        if (err != NO_ERROR) {
            nb_win_error("newplus", made, err);
            return 1;
        }
        printf("Added the template %s\n", nb_base_name(made));
        return 0;
    }
    return np_usage();
}
