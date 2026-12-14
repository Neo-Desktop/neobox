/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * winobj.cpp - The "winobj" applet. Shows the directories of the
 * object manager namespace.
 *
 * The functions are the same as those of WinObj, as a console list.
 *
 * Usage: winobj [-s] [path]
 *   -s    Also show the subdirectories.
 *   path  The object directory. The default is "\".
 *
 * For each object, the applet shows the name and the type. For a
 * symbolic link, it also shows the target. The data comes from
 * NtQueryDirectoryObject (ntdll.dll).
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbutil.h"

#define WO_DIRECTORY_QUERY 0x0001
#define WO_SYMLINK_QUERY 0x0001
#define WO_CASE_INSENSITIVE 0x0040

/* UNICODE_STRING. */
struct wo_ustr {
    USHORT length; /* In bytes. */
    USHORT max_length;
    WCHAR *buffer;
};

/* OBJECT_ATTRIBUTES. */
struct wo_attr {
    ULONG length;
    HANDLE root;
    struct wo_ustr *name;
    ULONG attributes;
    void *security;
    void *qos;
};

/* OBJECT_DIRECTORY_INFORMATION. */
struct wo_entry {
    struct wo_ustr name;
    struct wo_ustr type;
};

typedef LONG(WINAPI *wo_open_fn)(HANDLE *, ACCESS_MASK, struct wo_attr *);
typedef LONG(WINAPI *wo_query_fn)(HANDLE, void *, ULONG, BOOLEAN, BOOLEAN, ULONG *, ULONG *);
typedef LONG(WINAPI *wo_link_fn)(HANDLE, struct wo_ustr *, ULONG *);
typedef LONG(WINAPI *wo_close_fn)(HANDLE);

/* The ntdll.dll functions. */
struct wo_api {
    wo_open_fn open_dir;
    wo_open_fn open_link;
    wo_query_fn query;
    wo_link_fn link;
    wo_close_fn close;
};

/*
 * Opens the object path with the function open. access is the access
 * mask. Returns NULL if the open fails.
 */
static HANDLE wo_open(wo_open_fn open, const char *path, ACCESS_MASK access)
{
    WCHAR wpath[1024];
    struct wo_ustr us;
    struct wo_attr oa;
    HANDLE h = NULL;
    int n = MultiByteToWideChar(CP_ACP, 0, path, -1, wpath, 1024);

    if (n <= 0)
        return NULL;
    us.buffer = wpath;
    us.length = (USHORT)((n - 1) * 2);
    us.max_length = (USHORT)(n * 2);
    memset(&oa, 0, sizeof oa);
    oa.length = sizeof oa;
    oa.name = &us;
    oa.attributes = WO_CASE_INSENSITIVE;
    if (open(&h, access, &oa) < 0)
        return NULL;
    return h;
}

/*
 * Writes the target of the symbolic link path into out (size bytes).
 * Sets out to "" if the target is not known.
 */
static void wo_link_target(const struct wo_api *api, const char *path, char *out, int size)
{
    WCHAR buf[1024];
    struct wo_ustr us;
    ULONG got = 0;
    HANDLE h;

    out[0] = '\0';
    h = wo_open(api->open_link, path, WO_SYMLINK_QUERY);
    if (h == NULL)
        return;
    us.buffer = buf;
    us.length = 0;
    us.max_length = sizeof buf - 2;
    if (api->link(h, &us, &got) >= 0)
        nb_wide_to_ansi(us.buffer, us.length / 2, out, size);
    api->close(h);
}

/*
 * Writes the objects of the directory path. With recurse, also writes
 * the objects of each subdirectory. Returns FALSE if the applet cannot
 * open the directory.
 */
static BOOL wo_list(const struct wo_api *api, const char *path, BOOL recurse)
{
    union {
        struct wo_entry e;
        BYTE raw[4096];
    } buf;
    ULONG ctx = 0, got = 0;
    BOOL first = TRUE;
    HANDLE h = wo_open(api->open_dir, path, WO_DIRECTORY_QUERY);

    if (h == NULL)
        return FALSE;
    printf("%s\n", path);
    for (;;) {
        char name[512], type[64], full[1100], target[1024];
        if (api->query(h, &buf, sizeof buf, TRUE, first, &ctx, &got) != 0)
            break;
        first = FALSE;
        nb_wide_to_ansi(buf.e.name.buffer, buf.e.name.length / 2, name, sizeof name);
        nb_wide_to_ansi(buf.e.type.buffer, buf.e.type.length / 2, type, sizeof type);
        snprintf(full, sizeof full, "%s%s%s", path, path[1] == '\0' ? "" : "\\", name);
        if (lstrcmpA(type, "SymbolicLink") == 0) {
            wo_link_target(api, full, target, sizeof target);
            printf("   %-40s %-16s -> %s\n", name, type, target);
        } else {
            printf("   %-40s %s\n", name, type);
        }
    }
    api->close(h);
    if (!recurse)
        return TRUE;
    /* The second pass lists the subdirectories. */
    h = wo_open(api->open_dir, path, WO_DIRECTORY_QUERY);
    if (h == NULL)
        return TRUE;
    first = TRUE;
    ctx = 0;
    for (;;) {
        char name[512], type[64], full[1100];
        if (api->query(h, &buf, sizeof buf, TRUE, first, &ctx, &got) != 0)
            break;
        first = FALSE;
        nb_wide_to_ansi(buf.e.type.buffer, buf.e.type.length / 2, type, sizeof type);
        if (lstrcmpA(type, "Directory") != 0)
            continue;
        nb_wide_to_ansi(buf.e.name.buffer, buf.e.name.length / 2, name, sizeof name);
        snprintf(full, sizeof full, "%s%s%s", path, path[1] == '\0' ? "" : "\\", name);
        printf("\n");
        if (!wo_list(api, full, TRUE))
            printf("%s\n   (access denied)\n", full);
    }
    api->close(h);
    return TRUE;
}

/*
 * Entry function of the "winobj" applet.
 */
int nb_applet_winobj(int argc, char **argv)
{
    struct wo_api api;
    struct nb_getopt go;
    BOOL recurse = FALSE;
    char path[1024] = "\\";
    int c;

    memset(&go, 0, sizeof go);
    while ((c = nb_getopt(argc, argv, "s", &go)) != -1) {
        if (c != 's') {
            fprintf(stderr, "Usage: winobj [-s] [path]\n"
                            "  -s    Also show the subdirectories.\n"
                            "  path  The object directory. The default is \"\\\".\n");
            return 2;
        }
        recurse = TRUE;
    }
    if (go.index < argc - 1) {
        fprintf(stderr, "Usage: winobj [-s] [path]\n");
        return 2;
    }
    if (go.index == argc - 1) {
        const char *in = argv[go.index];
        size_t n;
        snprintf(path, sizeof path, "%s%s", in[0] == '\\' ? "" : "\\", in);
        n = strlen(path);
        while (n > 1 && path[n - 1] == '\\')
            path[--n] = '\0';
    }
    api.open_dir = (wo_open_fn)(void *)nb_proc("ntdll.dll", "NtOpenDirectoryObject");
    api.open_link = (wo_open_fn)(void *)nb_proc("ntdll.dll", "NtOpenSymbolicLinkObject");
    api.query = (wo_query_fn)(void *)nb_proc("ntdll.dll", "NtQueryDirectoryObject");
    api.link = (wo_link_fn)(void *)nb_proc("ntdll.dll", "NtQuerySymbolicLinkObject");
    api.close = (wo_close_fn)(void *)nb_proc("ntdll.dll", "NtClose");
    if (api.open_dir == NULL || api.open_link == NULL || api.query == NULL || api.link == NULL ||
        api.close == NULL) {
        fprintf(stderr, "winobj: this version of Windows has no object manager functions\n");
        return 1;
    }
    if (!wo_list(&api, path, recurse)) {
        fprintf(stderr, "winobj: cannot open the object directory %s\n", path);
        return 1;
    }
    return 0;
}
