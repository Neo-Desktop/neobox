/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * loadorder.cpp - The "loadorder" applet. Shows the order in which
 * Windows loads drivers and starts services.
 *
 * The functions are the same as those of LoadOrder.
 *
 * Usage: loadorder [-d] [-c]
 *   -d  Show the drivers only.
 *   -c  Write CSV.
 *
 * Windows loads the boot drivers first, then the system drivers, then
 * the automatic drivers and services. In each start type, the order of
 * the groups comes from Control\ServiceGroupOrder. In each group, the
 * order of the tags comes from Control\GroupOrderList. The order that
 * the applet shows is an estimate: Windows can change it when a driver
 * fails or when a driver depends on another one.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbutil.h"

#define LO_CONTROL "SYSTEM\\CurrentControlSet\\Control\\"
#define LO_SERVICES "SYSTEM\\CurrentControlSet\\Services"
#define LO_MAX_GROUPS 512

/* One driver or service. */
struct lo_item {
    char name[128];
    char group[128];
    char image[MAX_PATH];
    DWORD start, type, tag;
    BOOL has_tag;
    int group_pos; /* Index in ServiceGroupOrder, or LO_MAX_GROUPS. */
    int tag_pos;   /* Index in GroupOrderList, or a large value. */
};

/* The group order, from ServiceGroupOrder\List. */
static char lo_groups[LO_MAX_GROUPS][128];
static int lo_group_count;

/*
 * Reads the list of groups from Control\ServiceGroupOrder (a
 * REG_MULTI_SZ value) into lo_groups.
 */
static void lo_read_groups(void)
{
    static char buf[32768];
    DWORD type, len = sizeof buf - 2;
    const char *p;
    HKEY hk;

    lo_group_count = 0;
    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, LO_CONTROL "ServiceGroupOrder", 0, KEY_READ, &hk) !=
        ERROR_SUCCESS)
        return;
    if (RegQueryValueExA(hk, "List", NULL, &type, (BYTE *)buf, &len) == ERROR_SUCCESS &&
        type == REG_MULTI_SZ) {
        buf[len] = '\0';
        buf[len + 1] = '\0';
        for (p = buf; *p != '\0' && lo_group_count < LO_MAX_GROUPS; p += strlen(p) + 1)
            lstrcpynA(lo_groups[lo_group_count++], p, sizeof lo_groups[0]);
    }
    RegCloseKey(hk);
}

/*
 * Returns the index of the group name in lo_groups, or LO_MAX_GROUPS
 * if the name is empty or not in the list.
 */
static int lo_group_pos(const char *name)
{
    int i;

    if (name[0] == '\0')
        return LO_MAX_GROUPS;
    for (i = 0; i < lo_group_count; i++)
        if (lstrcmpiA(lo_groups[i], name) == 0)
            return i;
    return LO_MAX_GROUPS;
}

/*
 * Returns the index of tag in the GroupOrderList value of the group.
 * The value is a DWORD count and then the tags. Returns 0x7FFFFFFF if
 * the tag is not in the list.
 */
static int lo_tag_pos(const char *group, DWORD tag)
{
    DWORD buf[1024], type, len = sizeof buf, i;
    int pos = 0x7FFFFFFF;
    HKEY hk;

    if (group[0] == '\0')
        return pos;
    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, LO_CONTROL "GroupOrderList", 0, KEY_READ, &hk) !=
        ERROR_SUCCESS)
        return pos;
    if (RegQueryValueExA(hk, group, NULL, &type, (BYTE *)buf, &len) == ERROR_SUCCESS &&
        type == REG_BINARY && len >= 4) {
        for (i = 0; i < buf[0] && (i + 2) * 4 <= len; i++)
            if (buf[i + 1] == tag) {
                pos = (int)i;
                break;
            }
    }
    RegCloseKey(hk);
    return pos;
}

/*
 * Compares two items in load order: start type, group, tag, then name.
 * This is the compare function for qsort.
 */
static int lo_compare(const void *a, const void *b)
{
    const struct lo_item *x = (const struct lo_item *)a, *y = (const struct lo_item *)b;

    if (x->start != y->start)
        return x->start < y->start ? -1 : 1;
    if (x->group_pos != y->group_pos)
        return x->group_pos < y->group_pos ? -1 : 1;
    if (x->tag_pos != y->tag_pos)
        return x->tag_pos < y->tag_pos ? -1 : 1;
    return lstrcmpiA(x->name, y->name);
}

/*
 * Reads the services that start with Windows (Start 0, 1 or 2). With
 * drivers_only, reads the drivers only. Returns a new array that the
 * caller releases with nb_free(), and sets *count.
 */
static struct lo_item *lo_read(BOOL drivers_only, DWORD *count)
{
    struct lo_item *items = NULL;
    DWORD cap = 0, n = 0, i;
    HKEY hs;

    *count = 0;
    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, LO_SERVICES, 0, KEY_READ, &hs) != ERROR_SUCCESS)
        return NULL;
    for (i = 0;; i++) {
        struct lo_item it;
        DWORD len = sizeof it.name;
        HKEY hk;
        memset(&it, 0, sizeof it);
        if (RegEnumKeyExA(hs, i, it.name, &len, NULL, NULL, NULL, NULL) != ERROR_SUCCESS)
            break;
        if (RegOpenKeyExA(hs, it.name, 0, KEY_READ, &hk) != ERROR_SUCCESS)
            continue;
        len = sizeof it.start;
        if (RegQueryValueExA(hk, "Start", NULL, NULL, (BYTE *)&it.start, &len) != ERROR_SUCCESS ||
            it.start > 2) {
            RegCloseKey(hk);
            continue;
        }
        len = sizeof it.type;
        if (RegQueryValueExA(hk, "Type", NULL, NULL, (BYTE *)&it.type, &len) != ERROR_SUCCESS)
            it.type = 0;
        len = sizeof it.tag;
        it.has_tag =
            RegQueryValueExA(hk, "Tag", NULL, NULL, (BYTE *)&it.tag, &len) == ERROR_SUCCESS;
        len = sizeof it.group - 1;
        if (RegQueryValueExA(hk, "Group", NULL, NULL, (BYTE *)it.group, &len) != ERROR_SUCCESS)
            it.group[0] = '\0';
        len = sizeof it.image - 1;
        if (RegQueryValueExA(hk, "ImagePath", NULL, NULL, (BYTE *)it.image, &len) != ERROR_SUCCESS)
            it.image[0] = '\0';
        RegCloseKey(hk);
        /* Type 1 is a kernel driver, 2 a file system driver. 0x10 and up are services. */
        if (it.type == 0 || (drivers_only && (it.type & 0x3) == 0))
            continue;
        it.group_pos = lo_group_pos(it.group);
        it.tag_pos = it.has_tag ? lo_tag_pos(it.group, it.tag) : 0x7FFFFFFF;
        if (n == cap) {
            struct lo_item *more;
            cap = cap == 0 ? 256 : cap * 2;
            more = (struct lo_item *)nb_realloc(items, cap * sizeof *items);
            if (more == NULL)
                break;
            items = more;
        }
        items[n++] = it;
    }
    RegCloseKey(hs);
    if (items != NULL)
        qsort(items, n, sizeof *items, lo_compare);
    *count = n;
    return items;
}

/*
 * Writes a CSV field: in quotes, with each quote doubled.
 */
static void lo_csv(const char *text, BOOL last)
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
 * Entry function of the "loadorder" applet.
 */
int nb_applet_loadorder(int argc, char **argv)
{
    static const char *const starts[] = {"Boot", "System", "Automatic"};
    struct lo_item *items;
    struct nb_getopt go;
    BOOL drivers_only = FALSE, csv = FALSE;
    DWORD count, i;
    int c;

    memset(&go, 0, sizeof go);
    while ((c = nb_getopt(argc, argv, "dc", &go)) != -1) {
        switch (c) {
        case 'd': drivers_only = TRUE; break;
        case 'c': csv = TRUE; break;
        default:
            fprintf(stderr, "Usage: loadorder [-d] [-c]\n"
                            "  -d  Show the drivers only.\n"
                            "  -c  Write CSV.\n");
            return 2;
        }
    }
    if (go.index < argc) {
        fprintf(stderr, "Usage: loadorder [-d] [-c]\n");
        return 2;
    }
    if (nb_is_win9x()) {
        fprintf(stderr, "loadorder: Windows 9x has no service load order\n");
        return 1;
    }
    lo_read_groups();
    items = lo_read(drivers_only, &count);
    if (items == NULL && count == 0) {
        fprintf(stderr, "loadorder: cannot read the services\n");
        return 1;
    }
    if (csv)
        printf("\"Order\",\"Start\",\"Group\",\"Tag\",\"Name\",\"Type\",\"File\"\n");
    else
        printf("%5s  %-9s %-28s %5s  %-28s %s\n", "Order", "Start", "Group", "Tag", "Name",
               "File");
    for (i = 0; i < count; i++) {
        const struct lo_item *it = &items[i];
        char tag[16] = "", order[16];
        const char *kind = (it->type & 0x3) != 0 ? "Driver" : "Service";
        if (it->has_tag)
            wsprintfA(tag, "%lu", (unsigned long)it->tag);
        wsprintfA(order, "%lu", (unsigned long)i + 1);
        if (csv) {
            lo_csv(order, FALSE);
            lo_csv(starts[it->start], FALSE);
            lo_csv(it->group, FALSE);
            lo_csv(tag, FALSE);
            lo_csv(it->name, FALSE);
            lo_csv(kind, FALSE);
            lo_csv(it->image, TRUE);
        } else {
            printf("%5s  %-9s %-28.28s %5s  %-28.28s %s\n", order, starts[it->start], it->group,
                   tag, it->name, it->image);
        }
    }
    nb_free(items);
    return 0;
}
