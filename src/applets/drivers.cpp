/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * drivers.cpp - The "drivers" applet. Shows the device drivers that
 * are loaded in the kernel.
 *
 * The functions are the same as those of DriverView.
 *
 * Usage: drivers [-v] [-c] [text]
 *   -v    Also show the version, the company and the description.
 *   -c    Write CSV. The CSV always has the version columns.
 *   text  Show only the drivers with this text in the name or path.
 *
 * The list comes from EnumDeviceDrivers (psapi.dll). Windows 8.1 and
 * later show the load addresses to administrators only.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbutil.h"

typedef BOOL(WINAPI *dr_enum_fn)(void **, DWORD, DWORD *);
typedef DWORD(WINAPI *dr_name_fn)(void *, char *, DWORD);

/*
 * Converts a kernel path of a driver into a Win32 path. Examples:
 * "\SystemRoot\System32\x.sys", "\??\C:\x.sys", "\Windows\x.sys" and
 * "System32\x.sys". Writes the result into out (size bytes).
 */
static void dr_win32_path(const char *in, char *out, size_t size)
{
    char windir[MAX_PATH];
    UINT n = GetWindowsDirectoryA(windir, sizeof windir);

    if (n == 0 || n >= sizeof windir)
        lstrcpyA(windir, "C:\\Windows");
    if (CompareStringA(LOCALE_SYSTEM_DEFAULT, NORM_IGNORECASE, in, 12, "\\SystemRoot\\", 12) ==
        CSTR_EQUAL)
        snprintf(out, size, "%s\\%s", windir, in + 12);
    else if (strncmp(in, "\\??\\", 4) == 0)
        snprintf(out, size, "%s", in + 4);
    else if (in[0] == '\\')
        snprintf(out, size, "%c:%s", windir[0], in);
    else if (strchr(in, '\\') != NULL)
        snprintf(out, size, "%s\\%s", windir, in);
    else
        snprintf(out, size, "%s\\System32\\drivers\\%s", windir, in);
    out[size - 1] = '\0';
}

/*
 * Returns TRUE if text has needle, with no difference between capital
 * and small letters.
 */
static BOOL dr_has(const char *text, const char *needle)
{
    size_t n = strlen(needle), i, len = strlen(text);

    for (i = 0; i + n <= len; i++)
        if (CompareStringA(LOCALE_SYSTEM_DEFAULT, NORM_IGNORECASE, text + i, (int)n, needle,
                           (int)n) == CSTR_EQUAL)
            return TRUE;
    return FALSE;
}

/*
 * Writes a CSV field: in quotes, with each quote doubled.
 */
static void dr_csv(const char *text, BOOL last)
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
 * Writes the usage text.
 */
static void dr_usage(void)
{
    fprintf(stderr, "Usage: drivers [-v] [-c] [text]\n"
                    "  -v    Also show the version, the company and the description.\n"
                    "  -c    Write CSV.\n"
                    "  text  Show only the drivers with this text in the name or path.\n");
}

/*
 * Entry function of the "drivers" applet.
 */
int nb_applet_drivers(int argc, char **argv)
{
    dr_enum_fn enm = (dr_enum_fn)(void *)nb_proc("psapi.dll", "EnumDeviceDrivers");
    dr_name_fn base = (dr_name_fn)(void *)nb_proc("psapi.dll", "GetDeviceDriverBaseNameA");
    dr_name_fn file = (dr_name_fn)(void *)nb_proc("psapi.dll", "GetDeviceDriverFileNameA");
    struct nb_getopt go;
    BOOL verbose = FALSE, csv = FALSE;
    const char *filter = NULL;
    void **list = NULL;
    DWORD need = 0, count, i, shown = 0;
    int c;

    memset(&go, 0, sizeof go);
    while ((c = nb_getopt(argc, argv, "vc", &go)) != -1) {
        switch (c) {
        case 'v': verbose = TRUE; break;
        case 'c': csv = TRUE; break;
        default: dr_usage(); return 2;
        }
    }
    if (go.index < argc - 1) {
        dr_usage();
        return 2;
    }
    if (go.index == argc - 1)
        filter = argv[go.index];
    if (enm == NULL || base == NULL || file == NULL) {
        fprintf(stderr, "drivers: this version of Windows has no psapi.dll\n");
        return 1;
    }
    if (!enm(NULL, 0, &need) && need == 0) {
        nb_win_error("drivers", "EnumDeviceDrivers", GetLastError());
        return 1;
    }
    need += 64 * sizeof(void *);
    list = (void **)nb_alloc(need);
    if (list == NULL || !enm(list, need, &need)) {
        nb_win_error("drivers", "EnumDeviceDrivers", GetLastError());
        nb_free(list);
        return 1;
    }
    count = need / sizeof(void *);
    if (csv)
        printf("\"Name\",\"Address\",\"Path\",\"Version\",\"Company\",\"Description\"\n");
    else if (verbose)
        printf("%-24s %-18s %-16s %-24s %s\n", "Name", "Address", "Version", "Company", "Path");
    else
        printf("%-24s %-18s %s\n", "Name", "Address", "Path");
    for (i = 0; i < count; i++) {
        char name[MAX_PATH] = "", raw[MAX_PATH] = "", path[MAX_PATH], addr[24] = "";
        char ver[64] = "", company[128] = "", desc[256] = "";
        ULONGLONG a = (ULONGLONG)(ULONG_PTR)list[i];
        if (base(list[i], name, sizeof name) == 0 && file(list[i], raw, sizeof raw) == 0)
            continue;
        if (raw[0] == '\0')
            lstrcpynA(raw, name, sizeof raw);
        if (name[0] == '\0')
            lstrcpynA(name, nb_base_name(raw), sizeof name);
        dr_win32_path(raw, path, sizeof path);
        if (filter != NULL && !dr_has(name, filter) && !dr_has(path, filter))
            continue;
        if (a != 0)
            wsprintfA(addr, "0x%08lX%08lX", (unsigned long)(a >> 32), (unsigned long)a);
        else
            lstrcpyA(addr, "(hidden)");
        if (verbose || csv) {
            nb_version_string(path, "FileVersion", ver, sizeof ver);
            nb_version_string(path, "CompanyName", company, sizeof company);
            nb_version_string(path, "FileDescription", desc, sizeof desc);
        }
        if (csv) {
            dr_csv(name, FALSE);
            dr_csv(addr, FALSE);
            dr_csv(path, FALSE);
            dr_csv(ver, FALSE);
            dr_csv(company, FALSE);
            dr_csv(desc, TRUE);
        } else if (verbose) {
            printf("%-24s %-18s %-16.16s %-24.24s %s\n", name, addr, ver, company, path);
        } else {
            printf("%-24s %-18s %s\n", name, addr, path);
        }
        shown++;
    }
    nb_free(list);
    if (!csv)
        printf("\n%lu drivers\n", shown);
    return 0;
}
