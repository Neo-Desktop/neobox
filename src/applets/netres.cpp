/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * netres.cpp - The "netres" applet. Shows the resources of the Windows
 * network: the domains and workgroups, the computers in them, and the
 * shared folders and printers of each computer.
 *
 * The functions are the same as those of NetResView.
 *
 * Usage: netres [-m] [-d depth] [-c] [\\computer]
 *   (none)     Show the full network, from the top.
 *   \\computer Show only the shares of this computer.
 *   -m         Show the network drives and printers that are connected
 *              now (mapped), with their local names.
 *   -d         Go down this number of levels. The default is 3: the
 *              domains, the computers and the shares.
 *   -c         Write CSV.
 *
 * The applet uses the WNet functions of mpr.dll. The network list comes
 * from the Computer Browser service. Windows 10 and later have no such
 * service by default, so the full list can be empty there; a computer
 * name still operates.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbutil.h"

#define NR_BUFFER 16384

typedef DWORD(WINAPI *nr_open_fn)(DWORD, DWORD, DWORD, LPNETRESOURCEA, LPHANDLE);
typedef DWORD(WINAPI *nr_enum_fn)(HANDLE, LPDWORD, LPVOID, LPDWORD);
typedef DWORD(WINAPI *nr_close_fn)(HANDLE);

/* The WNet functions and the output settings. */
static struct {
    nr_open_fn open;
    nr_enum_fn enumerate;
    nr_close_fn close;
    BOOL csv;
    int count;
} nr;

/*
 * Returns the name of the display type of a resource, for example
 * "Domain" or "Share".
 */
static const char *nr_type_name(const NETRESOURCEA *r)
{
    switch (r->dwDisplayType) {
    case RESOURCEDISPLAYTYPE_NETWORK:
        return "Network";
    case RESOURCEDISPLAYTYPE_DOMAIN:
        return "Domain";
    case RESOURCEDISPLAYTYPE_SERVER:
        return "Computer";
    case RESOURCEDISPLAYTYPE_SHARE:
        if (r->dwType == RESOURCETYPE_PRINT)
            return "Printer";
        if (r->dwType == RESOURCETYPE_DISK)
            return "Folder";
        return "Share";
    case RESOURCEDISPLAYTYPE_GROUP:
        return "Group";
    default:
        return r->dwType == RESOURCETYPE_PRINT ? "Printer" : "Resource";
    }
}

/*
 * Shows one resource. level sets the indent of the text output.
 */
static void nr_show(const NETRESOURCEA *r, int level)
{
    const char *type = nr_type_name(r);
    const char *name = r->lpRemoteName ? r->lpRemoteName : "";
    const char *local = r->lpLocalName ? r->lpLocalName : "";
    const char *comment = r->lpComment ? r->lpComment : "";
    const char *provider = r->lpProvider ? r->lpProvider : "";

    if (nr.csv) {
        nb_csv_field(type, FALSE);
        nb_csv_field(name, FALSE);
        nb_csv_field(local, FALSE);
        nb_csv_field(comment, FALSE);
        nb_csv_field(provider, TRUE);
    } else {
        printf("%*s%-9s %s", level * 2, "", type, name);
        if (local[0])
            printf("  (%s)", local);
        if (comment[0])
            printf("  - %s", comment);
        printf("\n");
    }
    nr.count++;
}

/*
 * Enumerates the resources in the container parent (NULL for the top
 * of the network) with the scope scope. Goes down to depth more
 * levels. Returns the Windows error of the first enumeration, or
 * NO_ERROR.
 */
static DWORD nr_walk(NETRESOURCEA *parent, DWORD scope, int level, int depth)
{
    HANDLE h;
    BYTE *buf;
    DWORD rc;

    rc = nr.open(scope, RESOURCETYPE_ANY, 0, parent, &h);
    if (rc != NO_ERROR)
        return rc;
    buf = (BYTE *)nb_alloc(NR_BUFFER);
    if (buf == NULL) {
        nr.close(h);
        return ERROR_NOT_ENOUGH_MEMORY;
    }
    for (;;) {
        DWORD count = (DWORD)-1, size = NR_BUFFER, i;
        NETRESOURCEA *items = (NETRESOURCEA *)buf;

        rc = nr.enumerate(h, &count, buf, &size);
        if (rc != NO_ERROR)
            break;
        for (i = 0; i < count; i++) {
            nr_show(&items[i], level);
            if (scope == RESOURCE_GLOBALNET && depth > 1 &&
                (items[i].dwUsage & RESOURCEUSAGE_CONTAINER)) {
                DWORD sub = nr_walk(&items[i], scope, level + 1, depth - 1);
                if (sub != NO_ERROR && !nr.csv)
                    printf("%*s(cannot open: error %lu)\n", (level + 1) * 2, "", sub);
            }
        }
    }
    nb_free(buf);
    nr.close(h);
    return rc == ERROR_NO_MORE_ITEMS ? NO_ERROR : rc;
}

/*
 * Entry function of the "netres" applet.
 */
int nb_applet_netres(int argc, char **argv)
{
    struct nb_getopt go;
    BOOL mapped = FALSE, bad = FALSE;
    unsigned long depth = 3, n;
    NETRESOURCEA start;
    char server[MAX_PATH];
    DWORD rc;
    int c;

    memset(&go, 0, sizeof go);
    memset(&nr, 0, sizeof nr);
    while ((c = nb_getopt(argc, argv, "md:c", &go)) != -1) {
        if (c == 'm')
            mapped = TRUE;
        else if (c == 'd' && nb_parse_ulong(go.arg, &n) && n > 0 && n < 16)
            depth = n;
        else if (c == 'c')
            nr.csv = TRUE;
        else
            bad = TRUE;
    }
    if (bad || go.index + 1 < argc || (mapped && go.index < argc)) {
        fprintf(stderr, "Usage: netres [-m] [-d depth] [-c] [\\\\computer]\n"
                        "  -m  Show the connected network drives and printers.\n"
                        "  -d  Go down this number of levels (default 3).\n"
                        "  -c  Write CSV.\n");
        return 2;
    }
    nr.open = (nr_open_fn)(void *)nb_proc("mpr.dll", "WNetOpenEnumA");
    nr.enumerate = (nr_enum_fn)(void *)nb_proc("mpr.dll", "WNetEnumResourceA");
    nr.close = (nr_close_fn)(void *)nb_proc("mpr.dll", "WNetCloseEnum");
    if (nr.open == NULL || nr.enumerate == NULL || nr.close == NULL) {
        fprintf(stderr, "netres: this Windows has no network functions (mpr.dll)\n");
        return 1;
    }
    if (nr.csv)
        printf("\"Type\",\"Name\",\"Local Name\",\"Comment\",\"Provider\"\n");

    if (mapped) {
        rc = nr_walk(NULL, RESOURCE_CONNECTED, 0, 1);
    } else if (go.index < argc) {
        /* Accept "server" as well as "\\server". */
        if (argv[go.index][0] == '\\')
            lstrcpynA(server, argv[go.index], sizeof server);
        else
            sprintf(server, "\\\\%.*s", (int)sizeof server - 3, argv[go.index]);
        memset(&start, 0, sizeof start);
        start.dwScope = RESOURCE_GLOBALNET;
        start.dwType = RESOURCETYPE_ANY;
        start.dwDisplayType = RESOURCEDISPLAYTYPE_SERVER;
        start.dwUsage = RESOURCEUSAGE_CONTAINER;
        start.lpRemoteName = server;
        rc = nr_walk(&start, RESOURCE_GLOBALNET, 0, 1);
    } else {
        rc = nr_walk(NULL, RESOURCE_GLOBALNET, 0, (int)depth);
    }
    if (rc != NO_ERROR) {
        if (rc == ERROR_NO_NETWORK)
            fprintf(stderr, "netres: the network is not available\n");
        else
            nb_win_error("netres", "cannot read the network", rc);
        return 1;
    }
    if (!nr.csv && nr.count == 0)
        printf(mapped ? "No network connections.\n" : "No network resources found.\n");
    return 0;
}
