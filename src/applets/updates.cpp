/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * updates.cpp - The "updates" applet. Shows the Windows updates and
 * hotfixes that are installed on this computer.
 *
 * The functions are the same as those of WinUpdatesList.
 *
 * Usage: updates [-c] [text]
 *   -c    Write CSV.
 *   text  Show only the updates whose ID, name or product contains
 *         this text, for example KB5012170.
 *
 * The applet reads these registry keys under HKEY_LOCAL_MACHINE:
 *   SOFTWARE\Microsoft\Windows\CurrentVersion\Component Based Servicing
 *     \Packages            Vista and later ("CBS").
 *   SOFTWARE\Microsoft\Updates
 *                          2000, XP and Server 2003.
 *   SOFTWARE\Microsoft\Windows NT\CurrentVersion\Hotfix
 *                          NT 4.0 to XP.
 *   SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall
 *                          All versions: entries with a KB or Q number.
 * Each update shows one time, from the first source that has it.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbutil.h"

#define UP_WOW64_64KEY 0x0100
#define UP_MAX 4096
#define UP_CBS_KEY "SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Component Based Servicing\\Packages"
#define UP_CBS_INSTALLED 0x70

/* One update. */
struct up_item {
    char id[64];
    char name[160];
    char product[96];
    char date[32];
    char by[64];
    const char *source;
};

/* The list of updates and the settings. */
static struct {
    struct up_item *items;
    int count;
    REGSAM sam;
    const char *filter;
} up;

/*
 * Finds a KB or Q number ("KB" or "Q" and 6 or more digits) in text,
 * and writes it into out (size bytes). Returns TRUE if the text has
 * such a number.
 */
static BOOL up_find_kb(const char *text, char *out, int size)
{
    const char *p;

    for (p = text; *p; p++) {
        int skip = 0, digits = 0;

        if ((p[0] == 'K' || p[0] == 'k') && (p[1] == 'B' || p[1] == 'b'))
            skip = 2;
        else if ((p[0] == 'Q' || p[0] == 'q') && (p == text || !IsCharAlphaA(p[-1])))
            skip = 1;
        if (skip == 0)
            continue;
        while (p[skip + digits] >= '0' && p[skip + digits] <= '9')
            digits++;
        if (digits >= 6 && digits <= 8) {
            int n = skip + digits < size - 1 ? skip + digits : size - 1, i;
            for (i = 0; i < n; i++)
                out[i] = (char)(i < skip ? (p[i] & ~0x20) : p[i]);
            out[n] = '\0';
            return TRUE;
        }
    }
    return FALSE;
}

/*
 * Returns the item with the ID id, or NULL.
 */
static struct up_item *up_find(const char *id)
{
    int i;

    for (i = 0; i < up.count; i++)
        if (lstrcmpiA(up.items[i].id, id) == 0)
            return &up.items[i];
    return NULL;
}

/*
 * Adds an update to the list, if the list does not have its ID.
 * Returns the new item, or NULL if the ID is in the list or the list
 * is full.
 */
static struct up_item *up_add(const char *id, const char *source)
{
    struct up_item *it;

    if (up_find(id) != NULL || up.count >= UP_MAX)
        return NULL;
    it = &up.items[up.count++];
    memset(it, 0, sizeof *it);
    lstrcpynA(it->id, id, sizeof it->id);
    it->source = source;
    return it;
}

/*
 * Reads a string value of the key hk into buf (size bytes). buf gets
 * an empty string if the value is not present.
 */
static void up_value(HKEY hk, const char *name, char *buf, DWORD size)
{
    DWORD type, len = size - 1;

    buf[0] = '\0';
    if (RegQueryValueExA(hk, name, NULL, &type, (BYTE *)buf, &len) == ERROR_SUCCESS &&
        (type == REG_SZ || type == REG_EXPAND_SZ))
        buf[len < size ? len : size - 1] = '\0';
    else
        buf[0] = '\0';
}

/*
 * Converts a date in the form "yyyymmdd" (the form of the Uninstall
 * key) into "yyyy-mm-dd". Leaves other text as it is.
 */
static void up_fix_date(char *date)
{
    char tmp[32];
    int i;

    if (lstrlenA(date) != 8)
        return;
    for (i = 0; i < 8; i++)
        if (date[i] < '0' || date[i] > '9')
            return;
    sprintf(tmp, "%.4s-%.2s-%.2s", date, date + 4, date + 6);
    lstrcpyA(date, tmp);
}

/*
 * Reads the update packages of Component Based Servicing (Vista and
 * later). Only the packages with the name "Package_for_..." and the
 * state "installed" are updates.
 */
static void up_read_cbs(void)
{
    HKEY hk;
    DWORD i;
    char sub[256];

    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, UP_CBS_KEY, 0, KEY_READ | up.sam, &hk) !=
        ERROR_SUCCESS)
        return;
    for (i = 0; RegEnumKeyA(hk, i, sub, sizeof sub) == ERROR_SUCCESS; i++) {
        HKEY pk;
        DWORD state = 0, hi = 0, lo = 0, len, type;
        char id[64], *tilde;
        struct up_item *it;

        if (_strnicmp(sub, "Package_for_", 12) != 0)
            continue;
        if (RegOpenKeyExA(hk, sub, 0, KEY_READ | up.sam, &pk) != ERROR_SUCCESS)
            continue;
        len = sizeof state;
        RegQueryValueExA(pk, "CurrentState", NULL, &type, (BYTE *)&state, &len);
        if (state != UP_CBS_INSTALLED) {
            RegCloseKey(pk);
            continue;
        }
        if (!up_find_kb(sub, id, sizeof id)) {
            /* For example Package_for_RollupFix~...~10.0.19041.1234. */
            lstrcpynA(id, sub + 12, sizeof id);
            if ((tilde = strchr(id, '~')) != NULL)
                *tilde = '\0';
        }
        it = up_add(id, "CBS");
        if (it != NULL) {
            lstrcpynA(it->name, sub, sizeof it->name);
            if ((tilde = strchr(it->name, '~')) != NULL)
                *tilde = '\0';
            len = sizeof hi;
            RegQueryValueExA(pk, "InstallTimeHigh", NULL, &type, (BYTE *)&hi, &len);
            len = sizeof lo;
            RegQueryValueExA(pk, "InstallTimeLow", NULL, &type, (BYTE *)&lo, &len);
            if (hi != 0 || lo != 0) {
                FILETIME ft;
                ft.dwHighDateTime = hi;
                ft.dwLowDateTime = lo;
                nb_format_filetime(&ft, it->date);
            }
            up_value(pk, "InstallUser", it->by, sizeof it->by);
            lstrcpyA(it->product, "Windows");
        }
        RegCloseKey(pk);
    }
    RegCloseKey(hk);
}

/*
 * Reads SOFTWARE\Microsoft\Updates (Windows 2000 to Server 2003). The
 * key has the levels product, service pack (optional) and update.
 */
static void up_read_updates_key(HKEY hk, const char *product, int level)
{
    DWORD i;
    char sub[256];

    for (i = 0; RegEnumKeyA(hk, i, sub, sizeof sub) == ERROR_SUCCESS; i++) {
        HKEY sk;
        char id[64];

        if (RegOpenKeyExA(hk, sub, 0, KEY_READ | up.sam, &sk) != ERROR_SUCCESS)
            continue;
        if (level > 0 && up_find_kb(sub, id, sizeof id)) {
            struct up_item *it = up_add(id, "Updates");
            if (it != NULL) {
                up_value(sk, "Description", it->name, sizeof it->name);
                up_value(sk, "InstalledDate", it->date, sizeof it->date);
                up_value(sk, "InstalledBy", it->by, sizeof it->by);
                lstrcpynA(it->product, product, sizeof it->product);
            }
        } else if (level < 2) {
            up_read_updates_key(sk, level == 0 ? sub : product, level + 1);
        }
        RegCloseKey(sk);
    }
}

/*
 * Reads the Hotfix key of Windows NT 4.0 to XP.
 */
static void up_read_hotfix(void)
{
    HKEY hk;
    DWORD i;
    char sub[256];

    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, "SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\Hotfix",
                      0, KEY_READ | up.sam, &hk) != ERROR_SUCCESS)
        return;
    for (i = 0; RegEnumKeyA(hk, i, sub, sizeof sub) == ERROR_SUCCESS; i++) {
        HKEY sk;
        char id[64];
        struct up_item *it;

        if (!up_find_kb(sub, id, sizeof id))
            continue;
        if (RegOpenKeyExA(hk, sub, 0, KEY_READ | up.sam, &sk) != ERROR_SUCCESS)
            continue;
        it = up_add(id, "Hotfix");
        if (it != NULL) {
            up_value(sk, "Fix Description", it->name, sizeof it->name);
            if (it->name[0] == '\0')
                up_value(sk, "Comments", it->name, sizeof it->name);
            up_value(sk, "Installed On", it->date, sizeof it->date);
            up_value(sk, "Installed By", it->by, sizeof it->by);
            lstrcpyA(it->product, "Windows");
        }
        RegCloseKey(sk);
    }
    RegCloseKey(hk);
}

/*
 * Reads the entries of the Uninstall key that have a KB or Q number in
 * the key name or the display name.
 */
static void up_read_uninstall(REGSAM sam)
{
    HKEY hk;
    DWORD i;
    char sub[256];

    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, "SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall",
                      0, KEY_READ | sam, &hk) != ERROR_SUCCESS)
        return;
    for (i = 0; RegEnumKeyA(hk, i, sub, sizeof sub) == ERROR_SUCCESS; i++) {
        HKEY sk;
        char id[64], name[160], parent[96];
        struct up_item *it;

        if (RegOpenKeyExA(hk, sub, 0, KEY_READ | sam, &sk) != ERROR_SUCCESS)
            continue;
        up_value(sk, "DisplayName", name, sizeof name);
        up_value(sk, "ParentDisplayName", parent, sizeof parent);
        if (up_find_kb(sub, id, sizeof id) || up_find_kb(name, id, sizeof id)) {
            it = up_add(id, "Uninstall");
            if (it != NULL) {
                lstrcpynA(it->name, name, sizeof it->name);
                lstrcpynA(it->product, parent, sizeof it->product);
                up_value(sk, "InstallDate", it->date, sizeof it->date);
                up_fix_date(it->date);
                up_value(sk, "Publisher", it->by, sizeof it->by);
            }
        }
        RegCloseKey(sk);
    }
    RegCloseKey(hk);
}

/*
 * Entry function of the "updates" applet.
 */
int nb_applet_updates(int argc, char **argv)
{
    struct nb_getopt go;
    BOOL csv = FALSE, bad = FALSE;
    HKEY hk;
    int c, i, shown = 0;

    memset(&go, 0, sizeof go);
    memset(&up, 0, sizeof up);
    while ((c = nb_getopt(argc, argv, "c", &go)) != -1) {
        if (c == 'c')
            csv = TRUE;
        else
            bad = TRUE;
    }
    if (bad || go.index + 1 < argc) {
        fprintf(stderr, "Usage: updates [-c] [text]\n"
                        "  -c    Write CSV.\n"
                        "  text  Show only the updates that contain this text.\n");
        return 2;
    }
    up.filter = go.index < argc ? argv[go.index] : "";
    up.sam = nb_is_64bit_os() ? UP_WOW64_64KEY : 0;
    up.items = (struct up_item *)nb_alloc(UP_MAX * sizeof(struct up_item));
    if (up.items == NULL) {
        fprintf(stderr, "updates: not sufficient memory\n");
        return 1;
    }

    up_read_cbs();
    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, "SOFTWARE\\Microsoft\\Updates", 0, KEY_READ | up.sam,
                      &hk) == ERROR_SUCCESS) {
        up_read_updates_key(hk, "", 0);
        RegCloseKey(hk);
    }
    up_read_hotfix();
    up_read_uninstall(up.sam);
    if (up.sam != 0)
        up_read_uninstall(0x0200); /* KEY_WOW64_32KEY */

    if (csv)
        printf("\"ID\",\"Name\",\"Product\",\"Installed\",\"Installed By\",\"Source\"\n");
    else
        printf("%-12s %-20s %-10s %s\n", "ID", "Installed", "Source", "Name");
    for (i = 0; i < up.count; i++) {
        const struct up_item *it = &up.items[i];

        if (!nb_contains(it->id, up.filter) && !nb_contains(it->name, up.filter) &&
            !nb_contains(it->product, up.filter))
            continue;
        if (csv) {
            nb_csv_field(it->id, FALSE);
            nb_csv_field(it->name, FALSE);
            nb_csv_field(it->product, FALSE);
            nb_csv_field(it->date, FALSE);
            nb_csv_field(it->by, FALSE);
            nb_csv_field(it->source, TRUE);
        } else {
            printf("%-12s %-20s %-10s %s\n", it->id, it->date, it->source,
                   it->name[0] ? it->name : it->product);
        }
        shown++;
    }
    if (!csv)
        printf("\n%d updates.\n", shown);
    nb_free(up.items);
    return 0;
}
