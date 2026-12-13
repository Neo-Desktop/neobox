/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * listdlls.cpp - The "listdlls" applet. Shows the DLLs that processes
 * have loaded.
 *
 * The functions are the same as those of ListDLLs.
 *
 * Usage: listdlls [-r] [-v] [-d dll] [name | pid]
 *   -r      Show only DLLs that Windows relocated (moved from their
 *           preferred base address).
 *   -v      Also show the file version of each DLL.
 *   -d dll  Show only the processes that loaded a DLL whose path has
 *           this text.
 *
 * The module lists come from the Toolhelp32 functions (Windows 9x,
 * 2000 and later), or from psapi.dll (Windows NT 4.0). A 32-bit build
 * cannot read the modules of 64-bit processes: use the x64 build.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>
#include <tlhelp32.h>

#include "../applet.h"
#include "../lib/nbproc.h"
#include "../lib/nbutil.h"

#define LD_SNAPMODULE32 0x10

/* One loaded module. */
struct ld_mod {
    ULONGLONG base;          /* Address where Windows loaded it. */
    DWORD size;              /* Size of the image in memory. */
    char path[MAX_PATH];     /* Full path. */
};

/* Options of the applet. */
struct ld_opts {
    BOOL relocated;          /* -r */
    BOOL version;            /* -v */
    const char *dll;         /* -d text, or NULL. */
    const char *filter;      /* Process name or ID, or NULL. */
};

/* Data from psapi MODULEINFO. */
struct ld_modinfo {
    LPVOID base;             /* Base address. */
    DWORD size;              /* Size of the image. */
    LPVOID entry;            /* Entry point. */
};

typedef HANDLE(WINAPI *ld_snap_fn)(DWORD, DWORD);
typedef BOOL(WINAPI *ld_walk_fn)(HANDLE, MODULEENTRY32 *);
typedef BOOL(WINAPI *ld_enum_fn)(HANDLE, HMODULE *, DWORD, LPDWORD);
typedef DWORD(WINAPI *ld_name_fn)(HANDLE, HMODULE, LPSTR, DWORD);
typedef BOOL(WINAPI *ld_info_fn)(HANDLE, HMODULE, struct ld_modinfo *, DWORD);

/*
 * Writes the usage text to standard error.
 */
static void ld_usage(void)
{
    fprintf(stderr, "Usage: listdlls [-r] [-v] [-d dll] [name | pid]\n"
                    "  -r      Show only relocated DLLs.\n"
                    "  -v      Also show the file version of each DLL.\n"
                    "  -d dll  Show only processes that loaded this DLL.\n");
}

/*
 * Writes v as "0x" and hexadecimal digits into buf. digits is the
 * minimum number of digits. buf must have space for 24 characters.
 */
static void ld_hex(ULONGLONG v, int digits, char *buf)
{
    static const char hex[] = "0123456789abcdef";
    char tmp[20];
    int n = 0, o = 2;

    do {
        tmp[n++] = hex[(int)(v & 15)];
        v >>= 4;
    } while (v != 0 || n < digits);
    buf[0] = '0';
    buf[1] = 'x';
    while (n > 0)
        buf[o++] = tmp[--n];
    buf[o] = '\0';
}

/*
 * Returns the case-insensitive position of needle in hay, or NULL.
 */
static const char *ld_stristr(const char *hay, const char *needle)
{
    size_t n = strlen(needle);

    for (; *hay != '\0'; hay++)
        if (CompareStringA(LOCALE_SYSTEM_DEFAULT, NORM_IGNORECASE, hay,
                           (int)(strlen(hay) < n ? strlen(hay) : n), needle,
                           (int)n) == CSTR_EQUAL)
            return hay;
    return NULL;
}

/*
 * Reads the preferred base address from the PE header of a file.
 * Returns FALSE if the file is not a PE image.
 */
static BOOL ld_preferred_base(const char *path, ULONGLONG *base)
{
    BYTE buf[512];
    DWORD got, off;
    WORD magic;
    HANDLE h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                           OPEN_EXISTING, 0, NULL);
    BOOL ok;

    if (h == INVALID_HANDLE_VALUE)
        return FALSE;
    ok = ReadFile(h, buf, 64, &got, NULL) && got == 64 && buf[0] == 'M' && buf[1] == 'Z';
    if (ok) {
        memcpy(&off, buf + 0x3c, 4);
        ok = SetFilePointer(h, (LONG)off, NULL, FILE_BEGIN) != INVALID_SET_FILE_POINTER &&
             ReadFile(h, buf, 64, &got, NULL) && got == 64 &&
             memcmp(buf, "PE\0\0", 4) == 0;
    }
    CloseHandle(h);
    if (!ok)
        return FALSE;
    /* The optional header starts at offset 24 of the NT headers. */
    memcpy(&magic, buf + 24, 2);
    if (magic == 0x10b) {
        DWORD b;
        memcpy(&b, buf + 24 + 28, 4);
        *base = b;
    } else if (magic == 0x20b) {
        memcpy(base, buf + 24 + 24, 8);
    } else {
        return FALSE;
    }
    return TRUE;
}

/*
 * Writes the file version of a DLL as "a.b.c.d" into out (32 bytes).
 * Returns FALSE if the file has no version resource.
 */
static BOOL ld_file_version(const char *path, char *out)
{
    typedef DWORD(WINAPI * size_fn)(LPCSTR, LPDWORD);
    typedef BOOL(WINAPI * info_fn)(LPCSTR, DWORD, DWORD, LPVOID);
    typedef BOOL(WINAPI * query_fn)(LPCVOID, LPCSTR, LPVOID *, PUINT);
    size_fn vsize = (size_fn)(void *)nb_proc("version.dll", "GetFileVersionInfoSizeA");
    info_fn vinfo = (info_fn)(void *)nb_proc("version.dll", "GetFileVersionInfoA");
    query_fn vquery = (query_fn)(void *)nb_proc("version.dll", "VerQueryValueA");
    VS_FIXEDFILEINFO *ffi;
    DWORD dummy, size;
    UINT len;
    void *data;
    BOOL ok = FALSE;

    if (vsize == NULL || vinfo == NULL || vquery == NULL)
        return FALSE;
    size = vsize(path, &dummy);
    if (size == 0 || (data = nb_alloc(size)) == NULL)
        return FALSE;
    if (vinfo(path, 0, size, data) && vquery(data, "\\", (LPVOID *)&ffi, &len) &&
        len >= sizeof *ffi) {
        sprintf(out, "%u.%u.%u.%u", (unsigned)HIWORD(ffi->dwFileVersionMS),
                (unsigned)LOWORD(ffi->dwFileVersionMS),
                (unsigned)HIWORD(ffi->dwFileVersionLS),
                (unsigned)LOWORD(ffi->dwFileVersionLS));
        ok = TRUE;
    }
    nb_free(data);
    return ok;
}

/*
 * Gets the modules of process pid into a new array. Returns the
 * number of modules, or -1 with the Windows error in *err.
 */
static int ld_modules(DWORD pid, struct ld_mod **out, DWORD *err)
{
    ld_snap_fn snap = (ld_snap_fn)(void *)nb_proc("kernel32.dll", "CreateToolhelp32Snapshot");
    ld_walk_fn first = (ld_walk_fn)(void *)nb_proc("kernel32.dll", "Module32First");
    ld_walk_fn next = (ld_walk_fn)(void *)nb_proc("kernel32.dll", "Module32Next");
    struct ld_mod *mods = NULL;
    int n = 0, cap = 0;

    *out = NULL;
    if (snap != NULL && first != NULL && next != NULL) {
        MODULEENTRY32 me;
        DWORD flags = TH32CS_SNAPMODULE;
        HANDLE h;
        int tries = 0;

        if (sizeof(void *) == 8)
            flags |= LD_SNAPMODULE32;
        /* ERROR_BAD_LENGTH means that the process changed: try again. */
        do {
            h = snap(flags, pid);
        } while (h == INVALID_HANDLE_VALUE && GetLastError() == ERROR_BAD_LENGTH &&
                 ++tries < 5);
        if (h == INVALID_HANDLE_VALUE) {
            *err = GetLastError();
            return -1;
        }
        me.dwSize = sizeof me;
        if (first(h, &me)) {
            do {
                if (n == cap) {
                    void *p;
                    cap = cap ? cap * 2 : 64;
                    p = nb_realloc(mods, (size_t)cap * sizeof *mods);
                    if (p == NULL)
                        break;
                    mods = (struct ld_mod *)p;
                }
                mods[n].base = (ULONGLONG)(ULONG_PTR)me.modBaseAddr;
                mods[n].size = me.modBaseSize;
                lstrcpynA(mods[n].path, me.szExePath, MAX_PATH);
                n++;
                me.dwSize = sizeof me;
            } while (next(h, &me));
        }
        CloseHandle(h);
        *out = mods;
        return n;
    }
    {
        /* Windows NT 4.0: psapi.dll. */
        ld_enum_fn enm = (ld_enum_fn)(void *)nb_proc("psapi.dll", "EnumProcessModules");
        ld_name_fn name = (ld_name_fn)(void *)nb_proc("psapi.dll", "GetModuleFileNameExA");
        ld_info_fn info = (ld_info_fn)(void *)nb_proc("psapi.dll", "GetModuleInformation");
        HMODULE hm[1024];
        DWORD need = 0, i, count;
        HANDLE hp;

        if (enm == NULL || name == NULL || info == NULL) {
            *err = ERROR_PROC_NOT_FOUND;
            return -1;
        }
        hp = OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, FALSE, pid);
        if (hp == NULL) {
            *err = GetLastError();
            return -1;
        }
        if (!enm(hp, hm, sizeof hm, &need)) {
            *err = GetLastError();
            CloseHandle(hp);
            return -1;
        }
        count = need / sizeof hm[0];
        if (count > 1024)
            count = 1024;
        mods = (struct ld_mod *)nb_alloc((count + 1) * sizeof *mods);
        for (i = 0; mods != NULL && i < count; i++) {
            struct ld_modinfo mi;
            if (!info(hp, hm[i], &mi, sizeof mi))
                continue;
            mods[n].base = (ULONGLONG)(ULONG_PTR)mi.base;
            mods[n].size = mi.size;
            if (name(hp, hm[i], mods[n].path, MAX_PATH) == 0)
                strcpy(mods[n].path, "?");
            n++;
        }
        CloseHandle(hp);
        *out = mods;
        return n;
    }
}

/*
 * Writes the DLLs of one process, as the options tell. Returns TRUE
 * if it wrote the process.
 */
static BOOL ld_process(const struct ld_opts *o, const struct nb_proc *p)
{
    struct ld_mod *mods;
    char name[MAX_PATH], a[24], b[24];
    int digits = sizeof(void *) == 8 ? 16 : 8;
    DWORD err = 0;
    int n, i;

    n = ld_modules(p->pid, &mods, &err);
    nb_proc_display_name(p, name, sizeof name);
    if (n < 0) {
        if (o->dll == NULL && o->filter != NULL) {
            printf("------------------------------------------------------------"
                   "------------------\n%s pid: %lu\n",
                   name, (unsigned long)p->pid);
            nb_win_error("listdlls", "cannot read the modules", err);
        }
        return FALSE;
    }
    if (o->dll != NULL) {
        BOOL hit = FALSE;
        for (i = 0; i < n && !hit; i++)
            hit = ld_stristr(mods[i].path, o->dll) != NULL;
        if (!hit) {
            nb_free(mods);
            return FALSE;
        }
    }
    printf("------------------------------------------------------------"
           "------------------\n%s pid: %lu\n\n",
           name, (unsigned long)p->pid);
    printf("%-*s  %-10s  %s\n", digits + 2, "Base", "Size", "Path");
    for (i = 0; i < n; i++) {
        ULONGLONG pref = 0;
        BOOL moved = FALSE;
        char ver[32];

        if (o->dll != NULL && ld_stristr(mods[i].path, o->dll) == NULL)
            continue;
        if (o->relocated || o->version)
            moved = ld_preferred_base(mods[i].path, &pref) && pref != mods[i].base;
        if (o->relocated && !moved)
            continue;
        ld_hex(mods[i].base, digits, a);
        ld_hex(mods[i].size, 1, b);
        printf("%-*s  %-10s  %s\n", digits + 2, a, b, mods[i].path);
        if (moved && o->relocated) {
            ld_hex(pref, digits, a);
            printf("    Preferred base: %s\n", a);
        }
        if (o->version && ld_file_version(mods[i].path, ver))
            printf("    Version: %s\n", ver);
    }
    printf("\n");
    nb_free(mods);
    return TRUE;
}

/*
 * Entry function of the "listdlls" applet.
 */
int nb_applet_listdlls(int argc, char **argv)
{
    struct ld_opts o;
    struct nb_proclist pl;
    struct nb_getopt st;
    unsigned long shown = 0;
    DWORD i, rc;
    int c;

    memset(&o, 0, sizeof o);
    memset(&st, 0, sizeof st);
    while ((c = nb_getopt(argc, argv, "rvd:", &st)) != -1) {
        switch (c) {
        case 'r': o.relocated = TRUE; break;
        case 'v': o.version = TRUE; break;
        case 'd': o.dll = st.arg; break;
        default:
            ld_usage();
            return 2;
        }
    }
    if (st.index < argc)
        o.filter = argv[st.index];
    if (st.index + 1 < argc) {
        ld_usage();
        return 2;
    }
    nb_enable_privilege("SeDebugPrivilege");
    rc = nb_proc_snapshot(&pl, FALSE);
    if (rc != 0) {
        nb_win_error("listdlls", "cannot list the processes", rc);
        return 1;
    }
    for (i = 0; i < pl.count; i++) {
        const struct nb_proc *p = &pl.procs[i];
        if (p->pid == 0 || (p->pid == 4 && !nb_is_win9x()))
            continue; /* Idle and System have no user-mode modules. */
        if (o.filter != NULL && !nb_proc_match(p, o.filter, FALSE))
            continue;
        if (ld_process(&o, p))
            shown++;
    }
    nb_proc_free(&pl);
    if (shown == 0) {
        fprintf(stderr, "listdlls: no process agrees\n");
        return 1;
    }
    return 0;
}
