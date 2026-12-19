/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * which.cpp - The "which" applet. Finds the program file that a
 * command name starts, as which does on Linux.
 *
 * Usage: which [-a] name ...
 *   -a  Show all the matches, not only the first one.
 *
 * The applet looks in the current folder first and then in each folder
 * of PATH, as the command prompt does. A name without an extension
 * gets each extension of PATHEXT in turn (the default is
 * .COM;.EXE;.BAT;.CMD). If no file agrees and the name is a neobox
 * applet, the applet writes "name: neobox applet". The exit code is 1
 * if a name has no match.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbutil.h"

/*
 * Returns TRUE if path is an existing file (not a folder).
 */
static BOOL wh_is_file(const char *path)
{
    DWORD a = GetFileAttributesA(path);
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

/*
 * Tries the name in the folder dir with each extension. An empty dir
 * means that the name has its own folder part. Writes each match. Returns the number of matches (at most 1 if all is FALSE).
 */
static int wh_try_dir(const char *dir, const char *name, BOOL has_ext, const char *exts,
                      BOOL all)
{
    char path[MAX_PATH * 2], full[MAX_PATH * 2], ext[32];
    const char *p = exts;
    int found = 0;
    size_t len = strlen(dir);
    char *part;

    if (len + strlen(name) + 40 >= sizeof path)
        return 0;
    if (len == 0)
        lstrcpyA(path, name); /* The name has its own folder part. */
    else
        sprintf(path, "%s%s%s", dir, dir[len - 1] == '\\' || dir[len - 1] == '/' ? "" : "\\",
                name);
    if (has_ext && wh_is_file(path)) {
        if (GetFullPathNameA(path, sizeof full, full, &part) == 0)
            lstrcpynA(full, path, sizeof full);
        printf("%s\n", full);
        found++;
        if (!all)
            return found;
    }
    while (*p) {
        size_t n = 0;
        char trial[MAX_PATH * 2];

        while (*p && *p != ';' && n < sizeof ext - 1)
            ext[n++] = *p++;
        ext[n] = '\0';
        if (*p == ';')
            p++;
        if (n == 0)
            continue;
        sprintf(trial, "%s%s", path, ext);
        if (wh_is_file(trial)) {
            if (GetFullPathNameA(trial, sizeof full, full, &part) == 0)
                lstrcpynA(full, trial, sizeof full);
            printf("%s\n", full);
            found++;
            if (!all)
                return found;
        }
    }
    return found;
}

/*
 * Finds one name. Returns TRUE if it has a match.
 */
static BOOL wh_find(const char *name, BOOL all, const char *path_var, const char *exts)
{
    const char *dot = strrchr(name, '.');
    BOOL has_ext = dot != NULL && strchr(dot, '\\') == NULL && strchr(dot, '/') == NULL;
    const char *p = path_var;
    char dir[MAX_PATH * 2];
    int found;
    int i;

    /* A name with a folder part is tested as it is. */
    if (strchr(name, '\\') != NULL || strchr(name, '/') != NULL || strchr(name, ':') != NULL)
        return wh_try_dir("", name, has_ext, exts, all) > 0;
    found = wh_try_dir(".", name, has_ext, exts, all);
    while (*p && (all || found == 0)) {
        size_t n = 0;
        BOOL quoted = FALSE;
        while (*p && (*p != ';' || quoted) && n < sizeof dir - 1) {
            if (*p == '"')
                quoted = !quoted;
            else
                dir[n++] = *p;
            p++;
        }
        dir[n] = '\0';
        if (*p == ';')
            p++;
        if (n == 0)
            continue;
        found += wh_try_dir(dir, name, has_ext, exts, all);
    }
    if (found > 0)
        return TRUE;
    for (i = 0; nb_applets[i].name != NULL; i++)
        if (lstrcmpiA(nb_applets[i].name, name) == 0) {
            printf("%s: neobox applet\n", nb_applets[i].name);
            return TRUE;
        }
    return FALSE;
}

/*
 * Entry function of the "which" applet.
 */
int nb_applet_which(int argc, char **argv)
{
    struct nb_getopt go;
    BOOL all = FALSE, bad = FALSE;
    static char path_var[32768], exts[1024];
    int c, i, rc = 0;

    memset(&go, 0, sizeof go);
    while ((c = nb_getopt(argc, argv, "a", &go)) != -1) {
        if (c == 'a')
            all = TRUE;
        else
            bad = TRUE;
    }
    if (bad || go.index >= argc) {
        fprintf(stderr, "Usage: which [-a] name ...\n"
                        "  -a  Show all matches.\n");
        return 2;
    }
    if (GetEnvironmentVariableA("PATH", path_var, sizeof path_var) == 0)
        path_var[0] = '\0';
    if (GetEnvironmentVariableA("PATHEXT", exts, sizeof exts) == 0)
        lstrcpyA(exts, ".COM;.EXE;.BAT;.CMD");
    for (i = go.index; i < argc; i++) {
        if (!wh_find(argv[i], all, path_var, exts)) {
            fprintf(stderr, "which: no %s in (%s)\n", argv[i], path_var);
            rc = 1;
        }
    }
    return rc;
}
