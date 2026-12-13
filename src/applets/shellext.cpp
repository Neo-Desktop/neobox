/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * shellext.cpp - The "shellext" applet. Shows the shell extensions of
 * Explorer, and disables or enables them.
 *
 * The functions are the same as those of ShellExView.
 *
 * Usage: shellext [-m] [-c]          Show the shell extensions.
 *        shellext -d {CLSID}         Disable a shell extension.
 *        shellext -e {CLSID}         Enable a shell extension again.
 *   -m  Do not show extensions whose file comes from Microsoft.
 *   -c  Write CSV.
 *
 * The applet reads the shellex handlers of the file classes in
 * HKEY_CLASSES_ROOT (context menu, property sheet, drag and drop, copy
 * hook, column, icon and thumbnail handlers), the icon overlay and
 * shell execute hook lists, and the Approved list. Explorer does not
 * load a class that has a value in the Shell Extensions\Blocked key
 * (Windows 2000 and later, and Windows 98 and ME with the desktop
 * update). -d and -e change that key and need administrator rights.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbutil.h"

#define SX_CV "Software\\Microsoft\\Windows\\CurrentVersion"
#define SX_BLOCKED SX_CV "\\Shell Extensions\\Blocked"
#define SX_APPROVED SX_CV "\\Shell Extensions\\Approved"
#define SX_MAX 2048

/* One shell extension. */
struct sx_ext {
    char clsid[48];          /* Class ID, "{...}". */
    char name[128];          /* Name from the handler key or the class. */
    char types[160];         /* Handler types, separated by ", ". */
};

/* Options and the list of extensions. */
struct sx_state {
    BOOL hide_ms;            /* -m */
    BOOL csv;                /* -c */
    struct sx_ext *ext;      /* The extensions. */
    unsigned count;          /* Number of extensions. */
};

/*
 * Writes the usage text to standard error.
 */
static void sx_usage(void)
{
    fprintf(stderr, "Usage: shellext [-m] [-c]\n"
                    "       shellext -d {CLSID}\n"
                    "       shellext -e {CLSID}\n"
                    "  -m  Do not show extensions whose file comes from Microsoft.\n"
                    "  -c  Write CSV.\n"
                    "  -d  Disable the shell extension.\n"
                    "  -e  Enable the shell extension again.\n");
}

/*
 * Returns TRUE if the text has the form of a class ID, "{...}".
 */
static BOOL sx_is_clsid(const char *text)
{
    size_t n = strlen(text);
    return n >= 10 && n < 48 && text[0] == '{' && text[n - 1] == '}';
}

/*
 * Adds a class ID with its handler type to the list. If the class is
 * in the list already, adds only the type.
 */
static void sx_add(struct sx_state *s, const char *clsid, const char *name, const char *type)
{
    unsigned i;
    struct sx_ext *e = NULL;

    if (!sx_is_clsid(clsid))
        return;
    for (i = 0; i < s->count; i++)
        if (lstrcmpiA(s->ext[i].clsid, clsid) == 0) {
            e = &s->ext[i];
            break;
        }
    if (e == NULL) {
        if (s->count >= SX_MAX)
            return;
        e = &s->ext[s->count++];
        memset(e, 0, sizeof *e);
        lstrcpynA(e->clsid, clsid, sizeof e->clsid);
    }
    if (e->name[0] == '\0' && name != NULL && name[0] != '\0' && !sx_is_clsid(name))
        lstrcpynA(e->name, name, sizeof e->name);
    if (type != NULL && strstr(e->types, type) == NULL &&
        strlen(e->types) + strlen(type) + 3 < sizeof e->types) {
        if (e->types[0] != '\0')
            strcat(e->types, ", ");
        strcat(e->types, type);
    }
}

/*
 * Reads the handlers in HKCR\<cls>\shellex\<handler>. Each subkey is
 * one handler: its default value, or its name, is the class ID.
 */
static void sx_handlers(struct sx_state *s, const char *cls, const char *handler,
                        const char *type)
{
    char key[256], sub[256], path[512], clsid[128];
    DWORD i, len;
    HKEY h;

    sprintf(key, "%s\\shellex\\%s", cls, handler);
    if (RegOpenKeyExA(HKEY_CLASSES_ROOT, key, 0, KEY_READ, &h) != ERROR_SUCCESS)
        return;
    /* IconHandler and similar keys have the class ID as default value. */
    if (nb_reg_string(HKEY_CLASSES_ROOT, key, NULL, clsid, sizeof clsid, 0))
        sx_add(s, clsid, NULL, type);
    for (i = 0;; i++) {
        len = sizeof sub;
        if (RegEnumKeyExA(h, i, sub, &len, NULL, NULL, NULL, NULL) != ERROR_SUCCESS)
            break;
        sprintf(path, "%s\\%s", key, sub);
        if (nb_reg_string(HKEY_CLASSES_ROOT, path, NULL, clsid, sizeof clsid, 0) &&
            sx_is_clsid(clsid))
            sx_add(s, clsid, sub, type);
        else
            sx_add(s, sub, NULL, type);
    }
    RegCloseKey(h);
}

/*
 * Reads a key of HKLM whose subkeys are handlers with a class ID as
 * default value (icon overlays), or whose values name classes.
 */
static void sx_hklm_list(struct sx_state *s, const char *key, const char *type)
{
    char sub[256], path[512], clsid[128], name[256];
    DWORD i, len, dlen, vtype;
    HKEY h;

    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, key, 0, KEY_READ, &h) != ERROR_SUCCESS)
        return;
    for (i = 0;; i++) {
        len = sizeof sub;
        if (RegEnumKeyExA(h, i, sub, &len, NULL, NULL, NULL, NULL) != ERROR_SUCCESS)
            break;
        sprintf(path, "%s\\%s", key, sub);
        if (nb_reg_string(HKEY_LOCAL_MACHINE, path, NULL, clsid, sizeof clsid, 0))
            sx_add(s, clsid, sub, type);
    }
    for (i = 0;; i++) {
        len = sizeof name;
        dlen = sizeof clsid - 1;
        if (RegEnumValueA(h, i, name, &len, NULL, &vtype, (BYTE *)clsid, &dlen) !=
            ERROR_SUCCESS)
            break;
        clsid[vtype == REG_SZ ? dlen : 0] = '\0';
        if (sx_is_clsid(name))
            sx_add(s, name, clsid, type);
    }
    RegCloseKey(h);
}

/*
 * Gives names to the extensions in the list that have none, from the
 * Approved key (value name: class ID, data: name).
 */
static void sx_approved_names(struct sx_state *s)
{
    char name[256];
    unsigned i;

    for (i = 0; i < s->count; i++)
        if (s->ext[i].name[0] == '\0' &&
            nb_reg_string(HKEY_LOCAL_MACHINE, SX_APPROVED, s->ext[i].clsid, name,
                          sizeof name, 0) &&
            name[0] != '\0')
            lstrcpynA(s->ext[i].name, name, sizeof s->ext[i].name);
}

/*
 * Returns TRUE if the class ID has a value in the Blocked key.
 */
static BOOL sx_blocked(const char *clsid)
{
    HKEY h;
    LONG rc;

    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, SX_BLOCKED, 0, KEY_READ, &h) != ERROR_SUCCESS)
        return FALSE;
    rc = RegQueryValueExA(h, clsid, NULL, NULL, NULL, NULL);
    RegCloseKey(h);
    return rc == ERROR_SUCCESS;
}

/*
 * Writes a CSV field: in quotes, with each quote doubled.
 */
static void sx_csv(const char *text, BOOL last)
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
 * Disables (block is TRUE) or enables a shell extension with the
 * Blocked key. Returns the exit code.
 */
static int sx_set_blocked(const char *clsid, BOOL block)
{
    HKEY h;
    LONG rc;
    DWORD disp;

    if (!sx_is_clsid(clsid)) {
        fprintf(stderr, "shellext: %s is not a class ID such as {...}\n", clsid);
        return 2;
    }
    rc = RegCreateKeyExA(HKEY_LOCAL_MACHINE, SX_BLOCKED, 0, NULL, 0, KEY_READ | KEY_WRITE,
                         NULL, &h, &disp);
    if (rc != ERROR_SUCCESS) {
        nb_win_error("shellext", "cannot open the Blocked key", (DWORD)rc);
        return 1;
    }
    if (block) {
        char name[256];
        nb_clsid_info(clsid, name, sizeof name, NULL, 0, 0);
        rc = RegSetValueExA(h, clsid, 0, REG_SZ, (const BYTE *)name, (DWORD)strlen(name) + 1);
    } else {
        rc = RegDeleteValueA(h, clsid);
    }
    RegCloseKey(h);
    if (rc != ERROR_SUCCESS && !(rc == ERROR_FILE_NOT_FOUND && !block)) {
        nb_win_error("shellext", clsid, (DWORD)rc);
        return 1;
    }
    printf("%s %s. Restart Explorer to apply the change.\n", clsid,
           block ? "is disabled" : "is enabled");
    return 0;
}

/*
 * Entry function of the "shellext" applet.
 */
int nb_applet_shellext(int argc, char **argv)
{
    static const char *const classes[] = {"*", "AllFilesystemObjects", "Directory",
                                          "Directory\\Background", "Folder", "Drive",
                                          "lnkfile", "exefile", "DesktopBackground"};
    static const struct {
        const char *key;
        const char *type;
    } handlers[] = {{"ContextMenuHandlers", "Context Menu"},
                    {"PropertySheetHandlers", "Property Sheet"},
                    {"DragDropHandlers", "Drag and Drop"},
                    {"CopyHookHandlers", "Copy Hook"},
                    {"ColumnHandlers", "Column"},
                    {"IconHandler", "Icon Handler"},
                    {"{e357fccd-a995-4576-b01f-234630154e96}", "Thumbnail"},
                    {"{BB2E617C-0920-11d1-9A0B-00C04FC2D6C1}", "Thumbnail (old)"}};
    struct sx_state s;
    struct nb_getopt st;
    const char *disable = NULL, *enable = NULL;
    unsigned i, shown = 0;
    size_t c1, h1;
    int c;

    memset(&s, 0, sizeof s);
    memset(&st, 0, sizeof st);
    while ((c = nb_getopt(argc, argv, "mcd:e:", &st)) != -1) {
        switch (c) {
        case 'm': s.hide_ms = TRUE; break;
        case 'c': s.csv = TRUE; break;
        case 'd': disable = st.arg; break;
        case 'e': enable = st.arg; break;
        default:
            sx_usage();
            return 2;
        }
    }
    if (st.index < argc || (disable != NULL && enable != NULL)) {
        sx_usage();
        return 2;
    }
    if (disable != NULL)
        return sx_set_blocked(disable, TRUE);
    if (enable != NULL)
        return sx_set_blocked(enable, FALSE);

    s.ext = (struct sx_ext *)nb_alloc(SX_MAX * sizeof *s.ext);
    if (s.ext == NULL)
        return 1;
    for (c1 = 0; c1 < sizeof classes / sizeof classes[0]; c1++)
        for (h1 = 0; h1 < sizeof handlers / sizeof handlers[0]; h1++)
            sx_handlers(&s, classes[c1], handlers[h1].key, handlers[h1].type);
    sx_hklm_list(&s, SX_CV "\\Explorer\\ShellIconOverlayIdentifiers", "Icon Overlay");
    sx_hklm_list(&s, SX_CV "\\Explorer\\ShellExecuteHooks", "Shell Execute Hook");
    sx_approved_names(&s);

    if (s.csv)
        printf("Name,Type,CLSID,File,Company,Description,Disabled\n");
    for (i = 0; i < s.count; i++) {
        struct sx_ext *e = &s.ext[i];
        char cname[128], path[MAX_PATH], company[128], description[256];
        BOOL blocked;

        nb_clsid_info(e->clsid, cname, sizeof cname, path, sizeof path, 0);
        if (e->name[0] == '\0')
            lstrcpynA(e->name, cname[0] ? cname : e->clsid, sizeof e->name);
        company[0] = description[0] = '\0';
        if (path[0] != '\0') {
            char found[MAX_PATH];
            if (nb_command_image(path, found, sizeof found))
                lstrcpynA(path, found, sizeof path);
            nb_version_string(path, "CompanyName", company, sizeof company);
            nb_version_string(path, "FileDescription", description, sizeof description);
        }
        if (s.hide_ms && strstr(company, "Microsoft") != NULL)
            continue;
        blocked = sx_blocked(e->clsid);
        shown++;
        if (s.csv) {
            sx_csv(e->name, FALSE);
            sx_csv(e->types, FALSE);
            sx_csv(e->clsid, FALSE);
            sx_csv(path, FALSE);
            sx_csv(company, FALSE);
            sx_csv(description, FALSE);
            sx_csv(blocked ? "Yes" : "No", TRUE);
            continue;
        }
        printf("%s%s\n", e->name, blocked ? "  [disabled]" : "");
        printf("    Type:    %s\n", e->types);
        printf("    CLSID:   %s\n", e->clsid);
        printf("    File:    %s\n", path[0] ? path : "(no InprocServer32)");
        if (company[0] != '\0' || description[0] != '\0')
            printf("    Company: %s%s%s\n", company, description[0] ? " - " : "", description);
        printf("\n");
    }
    if (!s.csv)
        printf("%u shell extensions.\n", shown);
    nb_free(s.ext);
    return 0;
}
