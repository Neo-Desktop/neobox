/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * procicon.cpp - Process icons for the Processes and Details pages of
 * the taskmgr applet.
 *
 * The path of a process comes from QueryFullProcessImageNameA (Vista
 * and later), GetModuleFileNameExA (PSAPI.DLL, NT 4.0 and later) or
 * the first module of a Toolhelp32 snapshot (Windows 9x and 2000 and
 * later). The icon comes from SHGetFileInfoA. A process without a path
 * (for example "System") gets the icon of a program.
 *
 * The cache keeps one image for each path, so that many processes of
 * one program (for example svchost.exe) share one image.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>
#include <shellapi.h>
#include <tlhelp32.h>

#include "../../applet.h"
#include "../../lib/nbutil.h"
#include "procicon.h"

#define TM_ICON_CACHE 1024 /* Processes in the cache before it is cleared. */

/* One process in the cache. */
struct tm_icon_proc {
    DWORD pid;
    ULONGLONG create;
    int image;
};

/* One path in the cache. */
struct tm_icon_path {
    char path[MAX_PATH];
    int image;
};

static HIMAGELIST tm_il;
static int tm_il_w, tm_il_h, tm_il_icon;
static COLORREF tm_il_bg;
static struct tm_icon_proc tm_procs_cache[TM_ICON_CACHE];
static int tm_nprocs_cache;
static struct tm_icon_path *tm_paths;
static int tm_npaths;
static int tm_default_image = -2; /* -2: not made yet. */

/*
 * Makes the image list of the process icons. Each image is width by
 * height pixels; the icon (icon by icon pixels) is at the left and in
 * the vertical center. bg is the background color of the list.
 * Returns NULL on error.
 */
HIMAGELIST tm_icons_create(int width, int height, int icon, COLORREF bg)
{
    tm_icons_destroy();
    tm_il = ImageList_Create(width, height, ILC_COLORDDB | ILC_MASK, 16, 16);
    tm_il_w = width;
    tm_il_h = height;
    tm_il_icon = icon;
    tm_il_bg = bg;
    return tm_il;
}

/*
 * Releases the image list and the cache.
 */
void tm_icons_destroy(void)
{
    if (tm_il != NULL)
        ImageList_Destroy(tm_il);
    tm_il = NULL;
    nb_free(tm_paths);
    tm_paths = NULL;
    tm_npaths = 0;
    tm_nprocs_cache = 0;
    tm_default_image = -2;
}

/*
 * Finds the full path of the program of a process. Returns FALSE if
 * the path is not known.
 */
static BOOL tm_process_path(DWORD pid, char *path, DWORD size)
{
    typedef BOOL(WINAPI * query_fn)(HANDLE, DWORD, LPSTR, PDWORD);
    typedef DWORD(WINAPI * module_fn)(HANDLE, HMODULE, LPSTR, DWORD);
    typedef HANDLE(WINAPI * snap_fn)(DWORD, DWORD);
    typedef BOOL(WINAPI * first_fn)(HANDLE, MODULEENTRY32 *);
    query_fn query = (query_fn)(void *)nb_proc("kernel32.dll", "QueryFullProcessImageNameA");
    module_fn module = (module_fn)(void *)nb_proc("psapi.dll", "GetModuleFileNameExA");
    snap_fn snap = (snap_fn)(void *)nb_proc("kernel32.dll", "CreateToolhelp32Snapshot");
    first_fn first = (first_fn)(void *)nb_proc("kernel32.dll", "Module32First");
    HANDLE h;

    path[0] = '\0';
    if (pid == 0)
        return FALSE;
    if (query != NULL) {
        h = OpenProcess(0x1000 /* PROCESS_QUERY_LIMITED_INFORMATION */, FALSE, pid);
        if (h != NULL) {
            DWORD n = size;
            BOOL ok = query(h, 0, path, &n);
            CloseHandle(h);
            if (ok && path[0] != '\0')
                return TRUE;
        }
    }
    if (module != NULL) {
        h = OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, FALSE, pid);
        if (h != NULL) {
            DWORD n = module(h, NULL, path, size);
            CloseHandle(h);
            /* NT 4.0 can give "\SystemRoot\..." or "\??\C:\..." paths. */
            if (n > 4 && strncmp(path, "\\??\\", 4) == 0)
                memmove(path, path + 4, strlen(path + 4) + 1);
            if (n > 0 && path[1] == ':')
                return TRUE;
        }
    }
    if (snap != NULL && first != NULL) {
        h = snap(0x00000008 /* TH32CS_SNAPMODULE */, pid);
        if (h != INVALID_HANDLE_VALUE) {
            MODULEENTRY32 me;
            BOOL ok;
            memset(&me, 0, sizeof me);
            me.dwSize = sizeof me;
            ok = first(h, &me);
            CloseHandle(h);
            if (ok && me.szExePath[0] != '\0') {
                lstrcpynA(path, me.szExePath, (int)size);
                return TRUE;
            }
        }
    }
    path[0] = '\0';
    return FALSE;
}

/*
 * Draws an icon on the list background into a new image of the image
 * list. Returns the image index, or -1 on error.
 */
static int tm_add_icon(HICON icon)
{
    HDC screen, dc;
    HBITMAP bmp;
    HGDIOBJ old;
    HBRUSH bg;
    RECT r;
    int index;

    if (icon == NULL || tm_il == NULL)
        return -1;
    screen = GetDC(NULL);
    dc = CreateCompatibleDC(screen);
    bmp = CreateCompatibleBitmap(screen, tm_il_w, tm_il_h);
    ReleaseDC(NULL, screen);
    if (dc == NULL || bmp == NULL) {
        if (bmp != NULL)
            DeleteObject(bmp);
        if (dc != NULL)
            DeleteDC(dc);
        return -1;
    }
    old = SelectObject(dc, bmp);
    r.left = r.top = 0;
    r.right = tm_il_w;
    r.bottom = tm_il_h;
    bg = CreateSolidBrush(tm_il_bg);
    FillRect(dc, &r, bg);
    DeleteObject(bg);
    DrawIconEx(dc, 0, (tm_il_h - tm_il_icon) / 2, icon, tm_il_icon, tm_il_icon, 0, NULL,
               DI_NORMAL);
    SelectObject(dc, old);
    DeleteDC(dc);
    index = ImageList_AddMasked(tm_il, bmp, tm_il_bg);
    DeleteObject(bmp);
    return index;
}

/*
 * Returns the image index of the icon of a program: the default icon
 * if path is NULL. Returns -1 on error.
 */
static int tm_icon_of(const char *path)
{
    SHFILEINFOA fi;
    UINT size = tm_il_icon > 16 ? SHGFI_LARGEICON : SHGFI_SMALLICON;
    int index;

    memset(&fi, 0, sizeof fi);
    if (path != NULL &&
        SHGetFileInfoA(path, 0, &fi, sizeof fi, SHGFI_ICON | size) != 0 && fi.hIcon != NULL) {
        index = tm_add_icon(fi.hIcon);
        DestroyIcon(fi.hIcon);
        return index;
    }
    if (path != NULL)
        return -1;
    /* SHGFI_USEFILEATTRIBUTES needs shell32 4.71; then IDI_APPLICATION. */
    if (SHGetFileInfoA("program.exe", FILE_ATTRIBUTE_NORMAL, &fi, sizeof fi,
                       SHGFI_ICON | size | 0x000000010 /* SHGFI_USEFILEATTRIBUTES */) != 0 &&
        fi.hIcon != NULL) {
        index = tm_add_icon(fi.hIcon);
        DestroyIcon(fi.hIcon);
        return index;
    }
    return tm_add_icon(LoadIcon(NULL, IDI_APPLICATION));
}

/*
 * Returns the image index of the icon of a process, and adds the icon
 * to the image list if it is not there. pid and create identify the
 * process. Returns -1 if there is no icon.
 */
int tm_icons_get(DWORD pid, ULONGLONG create)
{
    char path[MAX_PATH];
    int i, image = -1;

    if (tm_il == NULL)
        return -1;
    for (i = 0; i < tm_nprocs_cache; i++)
        if (tm_procs_cache[i].pid == pid && tm_procs_cache[i].create == create)
            return tm_procs_cache[i].image;

    if (tm_nprocs_cache >= TM_ICON_CACHE) {
        /* Many processes came and went: start again. */
        ImageList_RemoveAll(tm_il);
        nb_free(tm_paths);
        tm_paths = NULL;
        tm_npaths = 0;
        tm_nprocs_cache = 0;
        tm_default_image = -2;
    }

    if (tm_process_path(pid, path, sizeof path)) {
        for (i = 0; i < tm_npaths; i++) {
            if (_stricmp(tm_paths[i].path, path) == 0) {
                image = tm_paths[i].image;
                break;
            }
        }
        if (i == tm_npaths) {
            struct tm_icon_path *np = (struct tm_icon_path *)nb_realloc(
                tm_paths, (size_t)(tm_npaths + 1) * sizeof *tm_paths);
            image = tm_icon_of(path);
            if (np != NULL) {
                tm_paths = np;
                lstrcpynA(tm_paths[tm_npaths].path, path, MAX_PATH);
                tm_paths[tm_npaths].image = image;
                tm_npaths++;
            }
        }
    }
    if (image < 0) {
        if (tm_default_image == -2)
            tm_default_image = tm_icon_of(NULL);
        image = tm_default_image;
    }
    tm_procs_cache[tm_nprocs_cache].pid = pid;
    tm_procs_cache[tm_nprocs_cache].create = create;
    tm_procs_cache[tm_nprocs_cache].image = image;
    tm_nprocs_cache++;
    return image;
}
