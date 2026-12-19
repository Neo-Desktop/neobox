/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * hosts.cpp - The "hosts" applet. Shows and edits the hosts file, as
 * the Hosts File Editor of PowerToys does.
 *
 * Usage: hosts [-c] [-f file]                        Show the entries.
 *        hosts [-f file] add address name... [-m text]  Add an entry.
 *        hosts [-f file] del name                    Remove a name.
 *        hosts [-f file] on|off name                 Turn entries on or off.
 *        hosts [-f file] path                        Show the file path.
 *   -c  Write CSV: state, address, names and comment.
 *   -f  Use this file, not the hosts file of Windows.
 *   -m  A comment for the new entry.
 *
 * An entry that is "off" stays in the file after a "#". Before each
 * change, the applet copies the file to hosts.neobox-backup. After a
 * change, it clears the DNS cache of Windows (2000 and later). To
 * change the hosts file of Windows NT, you must be an administrator.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbtext.h"
#include "../lib/nbutil.h"

/* One entry of the hosts file. */
struct hs_entry {
    BOOL active;       /* FALSE if the line starts with '#'. */
    char addr[64];     /* The IP address. */
    char names[1024];  /* The host names, separated by one space. */
    char comment[512]; /* The comment after the names, or empty. */
};

typedef BOOL(WINAPI *hs_flush_fn)(void);

/*
 * Returns TRUE if text looks like an IPv4 or IPv6 address: only
 * hexadecimal digits, dots, colons and '%', with a dot or a colon.
 */
static BOOL hs_is_addr(const char *text)
{
    BOOL sep = FALSE;

    if (*text == '\0')
        return FALSE;
    for (; *text != '\0'; text++) {
        if (*text == '.' || *text == ':')
            sep = TRUE;
        else if (strchr("0123456789abcdefABCDEF%", *text) == NULL)
            return FALSE;
    }
    return sep;
}

/*
 * Reads the next word of *p into out and moves *p after it. A word
 * stops at a space, a tab or '#'. Returns FALSE at the end.
 */
static BOOL hs_word(const char **p, char *out, size_t size)
{
    size_t n = 0;

    while (**p == ' ' || **p == '\t')
        (*p)++;
    if (**p == '\0' || **p == '#')
        return FALSE;
    while (**p != '\0' && **p != ' ' && **p != '\t' && **p != '#') {
        if (n + 1 < size)
            out[n++] = **p;
        (*p)++;
    }
    out[n] = '\0';
    return TRUE;
}

/*
 * Reads a line into e. Returns FALSE if the line is not an entry (an
 * empty line or a comment).
 */
static BOOL hs_parse(const char *line, struct hs_entry *e)
{
    const char *p = line;
    char word[256];

    memset(e, 0, sizeof *e);
    while (*p == ' ' || *p == '\t')
        p++;
    e->active = *p != '#';
    if (!e->active)
        p++;
    if (!hs_word(&p, e->addr, sizeof e->addr) || !hs_is_addr(e->addr))
        return FALSE;
    while (hs_word(&p, word, sizeof word)) {
        if (e->names[0] != '\0')
            lstrcatA(e->names, " ");
        if (lstrlenA(e->names) + lstrlenA(word) + 1 < (int)sizeof e->names)
            lstrcatA(e->names, word);
    }
    if (e->names[0] == '\0')
        return FALSE;
    while (*p == ' ' || *p == '\t')
        p++;
    if (*p == '#') {
        p++;
        while (*p == ' ')
            p++;
        lstrcpynA(e->comment, p, sizeof e->comment);
    }
    return TRUE;
}

/*
 * Returns TRUE if the names of e contain name (any case).
 */
static BOOL hs_has_name(const struct hs_entry *e, const char *name)
{
    const char *p = e->names;
    char word[256];

    while (hs_word(&p, word, sizeof word))
        if (lstrcmpiA(word, name) == 0)
            return TRUE;
    return FALSE;
}

/*
 * Writes the line of an entry into out.
 */
static void hs_format(const struct hs_entry *e, char *out, size_t size)
{
    _snprintf(out, size, "%s%s\t%s%s%s", e->active ? "" : "# ", e->addr, e->names,
              e->comment[0] != '\0' ? "\t# " : "", e->comment);
    out[size - 1] = '\0';
}

/*
 * Finds the path of the hosts file of Windows.
 */
static void hs_default_path(char *out, size_t size)
{
    char dir[MAX_PATH];

    if (nb_is_win9x()) {
        GetWindowsDirectoryA(dir, sizeof dir);
        _snprintf(out, size, "%s\\HOSTS", dir);
    } else {
        char raw[MAX_PATH];
        if (!nb_reg_string(HKEY_LOCAL_MACHINE,
                           "SYSTEM\\CurrentControlSet\\Services\\Tcpip\\Parameters",
                           "DataBasePath", raw, sizeof raw, 0))
            lstrcpyA(raw, "%SystemRoot%\\System32\\drivers\\etc");
        ExpandEnvironmentStringsA(raw, dir, sizeof dir);
        _snprintf(out, size, "%s\\hosts", dir);
    }
    out[size - 1] = '\0';
}

/*
 * Shows the entries of the file as a table or as CSV. Returns the exit
 * code.
 */
static int hs_list(const struct nb_lines *l, BOOL csv)
{
    struct hs_entry e;
    int i;

    if (csv)
        printf("\"State\",\"Address\",\"Names\",\"Comment\"\n");
    else
        printf("%-5s %-39s %s\n", "State", "Address", "Names");
    for (i = 0; i < l->count; i++) {
        if (!hs_parse(l->line[i], &e))
            continue;
        if (csv) {
            nb_csv_field(e.active ? "on" : "off", FALSE);
            nb_csv_field(e.addr, FALSE);
            nb_csv_field(e.names, FALSE);
            nb_csv_field(e.comment, TRUE);
        } else {
            printf("%-5s %-39s %s%s%s\n", e.active ? "on" : "off", e.addr, e.names,
                   e.comment[0] != '\0' ? "  # " : "", e.comment);
        }
    }
    return 0;
}

/*
 * Removes name from all entries, or turns the entries with name on or
 * off (mode 'd', '1' or '0'). Returns the number of changed entries,
 * or -1 if there is not sufficient memory.
 */
static int hs_change(struct nb_lines *l, const char *name, char mode)
{
    struct hs_entry e;
    char line[2048], word[256];
    int i, changed = 0;

    for (i = 0; i < l->count; i++) {
        if (!hs_parse(l->line[i], &e) || !hs_has_name(&e, name))
            continue;
        if (mode == 'd') {
            const char *p = e.names;
            char kept[sizeof e.names] = "";
            while (hs_word(&p, word, sizeof word)) {
                if (lstrcmpiA(word, name) == 0)
                    continue;
                if (kept[0] != '\0')
                    lstrcatA(kept, " ");
                lstrcatA(kept, word);
            }
            if (kept[0] == '\0') {
                nb_lines_remove(l, i--);
                changed++;
                continue;
            }
            lstrcpyA(e.names, kept);
        } else {
            BOOL on = mode == '1';
            if (e.active == on)
                continue;
            e.active = on;
        }
        hs_format(&e, line, sizeof line);
        if (!nb_lines_set(l, i, line))
            return -1;
        changed++;
    }
    return changed;
}

/*
 * Saves the file after a change and clears the DNS cache. Returns the
 * exit code.
 */
static int hs_save(const char *path, const struct nb_lines *l)
{
    hs_flush_fn flush = (hs_flush_fn)(void *)nb_proc("dnsapi.dll", "DnsFlushResolverCache");
    DWORD err = nb_lines_save(path, l, ".neobox-backup");

    if (err != NO_ERROR) {
        nb_win_error("hosts", err == ERROR_ACCESS_DENIED
                                  ? "cannot write the hosts file (run as an administrator)"
                                  : "cannot write the hosts file",
                     err);
        return 1;
    }
    if (flush != NULL)
        flush();
    return 0;
}

/*
 * Writes the usage text to standard error.
 */
static void hs_usage(void)
{
    fprintf(stderr, "Usage: hosts [-c] [-f file]\n"
                    "       hosts [-f file] add address name... [-m comment]\n"
                    "       hosts [-f file] del|on|off name\n"
                    "       hosts [-f file] path\n");
}

/*
 * Entry function of the "hosts" applet.
 */
int nb_applet_hosts(int argc, char **argv)
{
    struct nb_getopt go;
    struct nb_lines l;
    const char *file = NULL, *comment = NULL, *cmd;
    char path[MAX_PATH];
    BOOL csv = FALSE;
    DWORD err;
    int c, rc = 0, i, n;

    memset(&go, 0, sizeof go);
    for (;;) {
        c = nb_getopt(argc, argv, "cf:m:", &go);
        if (c == -1)
            break;
        if (c == 'c')
            csv = TRUE;
        else if (c == 'f')
            file = go.arg;
        else if (c == 'm')
            comment = go.arg;
        else {
            hs_usage();
            return 2;
        }
    }
    if (file != NULL)
        lstrcpynA(path, file, sizeof path);
    else
        hs_default_path(path, sizeof path);
    cmd = go.index < argc ? argv[go.index] : "list";
    n = argc - go.index;
    if (lstrcmpiA(cmd, "path") == 0 && n == 1) {
        printf("%s\n", path);
        return 0;
    }
    if (!((lstrcmpiA(cmd, "list") == 0 && n <= 1) || (lstrcmpiA(cmd, "add") == 0 && n >= 3) ||
          ((lstrcmpiA(cmd, "del") == 0 || lstrcmpiA(cmd, "on") == 0 ||
            lstrcmpiA(cmd, "off") == 0) && n == 2))) {
        hs_usage();
        return 2;
    }
    err = nb_lines_load(path, &l);
    if (err != NO_ERROR) {
        nb_win_error("hosts", path, err);
        return 1;
    }
    if (lstrcmpiA(cmd, "list") == 0) {
        rc = hs_list(&l, csv);
    } else if (lstrcmpiA(cmd, "add") == 0) {
        struct hs_entry e;
        char line[2048];
        memset(&e, 0, sizeof e);
        e.active = TRUE;
        lstrcpynA(e.addr, argv[go.index + 1], sizeof e.addr);
        if (!hs_is_addr(e.addr)) {
            fprintf(stderr, "hosts: %s is not an IP address\n", e.addr);
            nb_lines_free(&l);
            return 2;
        }
        for (i = go.index + 2; i < argc; i++) {
            if (lstrcmpA(argv[i], "-m") == 0 && i + 1 < argc) {
                comment = argv[++i];
                continue;
            }
            if (e.names[0] != '\0')
                lstrcatA(e.names, " ");
            if (lstrlenA(e.names) + lstrlenA(argv[i]) + 1 >= (int)sizeof e.names)
                break;
            lstrcatA(e.names, argv[i]);
        }
        if (e.names[0] == '\0') {
            hs_usage();
            nb_lines_free(&l);
            return 2;
        }
        if (comment != NULL)
            lstrcpynA(e.comment, comment, sizeof e.comment);
        hs_format(&e, line, sizeof line);
        if (!nb_lines_insert(&l, l.count, line)) {
            fprintf(stderr, "hosts: not sufficient memory\n");
            rc = 1;
        } else {
            rc = hs_save(path, &l);
            if (rc == 0)
                printf("Added: %s\n", line);
        }
    } else {
        char mode = lstrcmpiA(cmd, "del") == 0 ? 'd' : lstrcmpiA(cmd, "on") == 0 ? '1' : '0';
        int changed = hs_change(&l, argv[go.index + 1], mode);
        if (changed < 0) {
            fprintf(stderr, "hosts: not sufficient memory\n");
            rc = 1;
        } else if (changed == 0) {
            fprintf(stderr, "hosts: no entry to change for %s\n", argv[go.index + 1]);
            rc = 1;
        } else {
            rc = hs_save(path, &l);
            if (rc == 0)
                printf("Changed %d entries.\n", changed);
        }
    }
    nb_lines_free(&l);
    return rc;
}
