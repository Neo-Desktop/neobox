/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * folders.cpp - The "folders" applet. Shows the special folders of
 * Windows (Desktop, Start Menu, Application Data and others) and their
 * paths. It can open a special folder in Explorer.
 *
 * The functions are the same as those of SpecialFoldersView.
 *
 * Usage: folders [-c] [-o name] [text]
 *   -c       Write CSV.
 *   -o name  Open the special folder with this name (or CSIDL number)
 *            in Explorer.
 *   text     Show only the folders whose name or path contains this
 *            text.
 *
 * The applet uses SHGetSpecialFolderLocation and SHGetPathFromIDListA.
 * These functions are in Windows 95 and NT 4.0 and later.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbutil.h"

/* One special folder: its CSIDL number and its name. */
struct sf_folder {
    int csidl;
    const char *name;
};

/* The special folders, in CSIDL order. */
static const struct sf_folder sf_folders[] = {
    {0x0000, "Desktop"},
    {0x0002, "Programs"},
    {0x0005, "My Documents"},
    {0x0006, "Favorites"},
    {0x0007, "Startup"},
    {0x0008, "Recent"},
    {0x0009, "SendTo"},
    {0x000B, "Start Menu"},
    {0x000D, "My Music"},
    {0x000E, "My Videos"},
    {0x0010, "Desktop Directory"},
    {0x0013, "NetHood"},
    {0x0014, "Fonts"},
    {0x0015, "Templates"},
    {0x0016, "Common Start Menu"},
    {0x0017, "Common Programs"},
    {0x0018, "Common Startup"},
    {0x0019, "Common Desktop"},
    {0x001A, "Application Data"},
    {0x001B, "PrintHood"},
    {0x001C, "Local Application Data"},
    {0x001F, "Common Favorites"},
    {0x0020, "Internet Cache"},
    {0x0021, "Cookies"},
    {0x0022, "History"},
    {0x0023, "Common Application Data"},
    {0x0024, "Windows"},
    {0x0025, "System"},
    {0x0026, "Program Files"},
    {0x0027, "My Pictures"},
    {0x0028, "Profile"},
    {0x0029, "System (x86)"},
    {0x002A, "Program Files (x86)"},
    {0x002B, "Common Files"},
    {0x002C, "Common Files (x86)"},
    {0x002D, "Common Templates"},
    {0x002E, "Common Documents"},
    {0x002F, "Common Administrative Tools"},
    {0x0030, "Administrative Tools"},
    {0x0035, "Common Music"},
    {0x0036, "Common Pictures"},
    {0x0037, "Common Videos"},
    {0x0038, "Resources"},
    {0x003B, "CD Burning"},
};

typedef HRESULT(WINAPI *sf_location_fn)(HWND, int, void **);
typedef BOOL(WINAPI *sf_path_fn)(const void *, LPSTR);
typedef void(WINAPI *sf_free_fn)(void *);
typedef HINSTANCE(WINAPI *sf_exec_fn)(HWND, LPCSTR, LPCSTR, LPCSTR, LPCSTR, INT);

/* The shell32.dll functions of the applet. */
struct sf_api {
    sf_location_fn location; /* SHGetSpecialFolderLocation */
    sf_path_fn path;         /* SHGetPathFromIDListA */
    sf_free_fn free_idl;     /* ILFree (ordinal 155), or NULL */
};

/*
 * Gets the path of the special folder csidl into out (MAX_PATH bytes).
 * Returns FALSE if the folder does not exist on this computer, or if
 * it is not a file system folder.
 */
static BOOL sf_get(const struct sf_api *api, int csidl, char *out)
{
    void *idl = NULL;
    BOOL ok;

    out[0] = '\0';
    if (FAILED(api->location(NULL, csidl, &idl)) || idl == NULL)
        return FALSE;
    ok = api->path(idl, out) && out[0] != '\0';
    /* The shell allocates the ID list with its task allocator. ILFree
     * frees it on all versions. */
    if (api->free_idl != NULL)
        api->free_idl(idl);
    return ok;
}

/*
 * Finds a special folder by its name (without case) or its CSIDL
 * number. Returns -1 if no folder has this name.
 */
static int sf_find(const char *name)
{
    unsigned long n;
    size_t i;

    if (nb_parse_ulong(name, &n))
        return (int)n;
    for (i = 0; i < sizeof sf_folders / sizeof sf_folders[0]; i++) {
        if (lstrcmpiA(sf_folders[i].name, name) == 0)
            return sf_folders[i].csidl;
    }
    return -1;
}

/*
 * Entry function of the "folders" applet.
 */
int nb_applet_folders(int argc, char **argv)
{
    struct sf_api api;
    struct nb_getopt go;
    const char *open_name = NULL, *text = "";
    BOOL csv = FALSE, bad = FALSE;
    char path[MAX_PATH], id[16];
    size_t i;
    int c;

    memset(&go, 0, sizeof go);
    while ((c = nb_getopt(argc, argv, "co:", &go)) != -1) {
        if (c == 'c')
            csv = TRUE;
        else if (c == 'o')
            open_name = go.arg;
        else
            bad = TRUE;
    }
    if (bad || argc - go.index > 1) {
        fprintf(stderr, "Usage: folders [-c] [-o name] [text]\n"
                        "  -c       Write CSV.\n"
                        "  -o name  Open this special folder in Explorer.\n"
                        "  text     Show only the folders that contain this text.\n");
        return 2;
    }
    if (go.index < argc)
        text = argv[go.index];

    api.location = (sf_location_fn)(void *)nb_proc("shell32.dll", "SHGetSpecialFolderLocation");
    api.path = (sf_path_fn)(void *)nb_proc("shell32.dll", "SHGetPathFromIDListA");
    api.free_idl = (sf_free_fn)(void *)GetProcAddress(LoadLibraryA("shell32.dll"),
                                                      (LPCSTR)(ULONG_PTR)155);
    if (api.location == NULL || api.path == NULL) {
        fprintf(stderr, "folders: this version of Windows has no special folders\n");
        return 1;
    }

    if (open_name != NULL) {
        int csidl = sf_find(open_name);
        if (csidl < 0 || !sf_get(&api, csidl, path)) {
            fprintf(stderr, "folders: %s: special folder not found\n", open_name);
            return 1;
        }
        sf_exec_fn exec = (sf_exec_fn)(void *)nb_proc("shell32.dll", "ShellExecuteA");
        if (exec == NULL ||
            (ULONG_PTR)exec(NULL, "open", path, NULL, NULL, SW_SHOWNORMAL) <= 32) {
            fprintf(stderr, "folders: cannot open %s\n", path);
            return 1;
        }
        printf("%s\n", path);
        return 0;
    }

    if (csv)
        printf("\"Name\",\"CSIDL\",\"Path\",\"Exists\"\n");
    else
        printf("%-28s %-6s %s\n", "Name", "CSIDL", "Path");
    for (i = 0; i < sizeof sf_folders / sizeof sf_folders[0]; i++) {
        if (!sf_get(&api, sf_folders[i].csidl, path))
            continue;
        if (!nb_contains(sf_folders[i].name, text) && !nb_contains(path, text))
            continue;
        sprintf(id, "0x%04X", (unsigned)sf_folders[i].csidl);
        if (csv) {
            nb_csv_field(sf_folders[i].name, FALSE);
            nb_csv_field(id, FALSE);
            nb_csv_field(path, FALSE);
            nb_csv_field(GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES ? "Yes" : "No",
                         TRUE);
        } else {
            printf("%-28s %-6s %s\n", sf_folders[i].name, id, path);
        }
    }
    return 0;
}
