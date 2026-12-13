/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * info.cpp - The "info" applet. Shows system information.
 *
 * The functions are the same as those of PsInfo.
 *
 * Usage: info [-d] [-s]
 *   -d  Show the disk volumes.
 *   -s  Show the installed software.
 *
 * On the NT family, the applet reads
 *   HKLM\SOFTWARE\Microsoft\Windows NT\CurrentVersion.
 * On Windows 9x, it reads
 *   HKLM\SOFTWARE\Microsoft\Windows\CurrentVersion.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbutil.h"

#ifndef KEY_WOW64_64KEY
#define KEY_WOW64_64KEY 0x0100
#endif
#ifndef KEY_WOW64_32KEY
#define KEY_WOW64_32KEY 0x0200
#endif

#define INFO_NT_KEY "SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion"
#define INFO_9X_KEY "SOFTWARE\\Microsoft\\Windows\\CurrentVersion"
#define INFO_CPU_KEY "HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0"
#define INFO_UNINSTALL "SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall"

/* MEMORYSTATUSEX, which old headers do not have under this name. */
struct info_memex {
    DWORD length;
    DWORD load;
    ULONGLONG total_phys;
    ULONGLONG avail_phys;
    ULONGLONG total_page;
    ULONGLONG avail_page;
    ULONGLONG total_virtual;
    ULONGLONG avail_virtual;
    ULONGLONG avail_ext_virtual;
};

/* DISPLAY_DEVICEA. */
struct info_display {
    DWORD cb;
    CHAR name[32];
    CHAR string[128];
    DWORD flags;
    CHAR id[128];
    CHAR key[128];
};

/*
 * Returns the registry view flag for this program. On 64-bit Windows,
 * a 32-bit program must ask for the 64-bit view to see the true data.
 * Windows 9x and NT 4.0 do not accept this flag.
 */
static REGSAM info_view(void)
{
    return nb_is_wow64() ? KEY_WOW64_64KEY : 0;
}

/*
 * Writes one "label: value" line with the labels in one column.
 */
static void info_line(const char *label, const char *value)
{
    char l[64];

    _snprintf(l, sizeof l, "%s:", label);
    l[sizeof l - 1] = '\0';
    printf("%-27s%s\n", l, value);
}

/*
 * Writes the uptime as "D days H hours M minutes S seconds".
 */
static void info_uptime(void)
{
    ULONGLONG s = nb_uptime_ms() / 1000ULL;
    char buf[96];

    sprintf(buf, "%lu days %lu hours %lu minutes %lu seconds",
            (unsigned long)(s / 86400ULL), (unsigned long)((s / 3600ULL) % 24ULL),
            (unsigned long)((s / 60ULL) % 60ULL), (unsigned long)(s % 60ULL));
    info_line("Uptime", buf);
}

/*
 * Writes the version lines: kernel version, product type, product
 * version, service pack, build number, owner and organization.
 */
static void info_version(void)
{
    const struct nb_os *os = nb_os_version();
    BOOL nt = os->platform == VER_PLATFORM_WIN32_NT;
    const char *key = nt ? INFO_NT_KEY : INFO_9X_KEY;
    REGSAM view = info_view();
    char buf[256], buf2[128], line[400];

    if (!nb_reg_string(HKEY_LOCAL_MACHINE, key, "ProductName", buf, sizeof buf, view))
        lstrcpyA(buf, nt ? "Windows NT" : "Windows");
    if (nt && nb_reg_string(HKEY_LOCAL_MACHINE, key, "CurrentType", buf2, sizeof buf2, view))
        _snprintf(line, sizeof line, "%s, %s", buf, buf2);
    else
        _snprintf(line, sizeof line, "%s", buf);
    line[sizeof line - 1] = '\0';
    info_line("Kernel version", line);

    if (nt) {
        const char *type = "Unknown";
        nb_reg_string(HKEY_LOCAL_MACHINE,
                      "SYSTEM\\CurrentControlSet\\Control\\ProductOptions",
                      "ProductType", buf, sizeof buf, view);
        if (_stricmp(buf, "WinNT") == 0)
            type = "Workstation";
        else if (_stricmp(buf, "ServerNT") == 0)
            type = "Server";
        else if (_stricmp(buf, "LanmanNT") == 0)
            type = "Domain controller";
        if (nb_reg_string(HKEY_LOCAL_MACHINE, key, "EditionID", buf2, sizeof buf2, view))
            _snprintf(line, sizeof line, "%s (%s)", type, buf2);
        else
            _snprintf(line, sizeof line, "%s", type);
        line[sizeof line - 1] = '\0';
        info_line("Product type", line);
    } else {
        info_line("Product type", "Windows 9x");
    }

    sprintf(line, "%lu.%lu", (unsigned long)os->major, (unsigned long)os->minor);
    info_line("Product version", line);
    info_line("Service pack", os->csd[0] != '\0' ? os->csd : "0");
    sprintf(line, "%lu", (unsigned long)os->build);
    info_line("Kernel build number", line);

    nb_reg_string(HKEY_LOCAL_MACHINE, key, "RegisteredOrganization", buf, sizeof buf, view);
    info_line("Registered organization", buf);
    nb_reg_string(HKEY_LOCAL_MACHINE, key, "RegisteredOwner", buf, sizeof buf, view);
    info_line("Registered owner", buf);

    /* IE 10 and later keep the true version in svcVersion. */
    if (!nb_reg_string(HKEY_LOCAL_MACHINE, "SOFTWARE\\Microsoft\\Internet Explorer",
                       "svcVersion", buf, sizeof buf, view) &&
        !nb_reg_string(HKEY_LOCAL_MACHINE, "SOFTWARE\\Microsoft\\Internet Explorer",
                       "Version", buf, sizeof buf, view))
        lstrcpyA(buf, "Not installed");
    info_line("IE version", buf);
}

/*
 * Writes the system root, processors, processor speed and type,
 * physical memory and video driver.
 */
static void info_hardware(void)
{
    typedef UINT(WINAPI * sysdir_fn)(LPSTR, UINT);
    typedef BOOL(WINAPI * memex_fn)(struct info_memex *);
    typedef BOOL(WINAPI * enum_disp_fn)(LPCSTR, DWORD, struct info_display *, DWORD);
    sysdir_fn sysdir =
        (sysdir_fn)(void *)nb_proc("kernel32.dll", "GetSystemWindowsDirectoryA");
    memex_fn memex = (memex_fn)(void *)nb_proc("kernel32.dll", "GlobalMemoryStatusEx");
    enum_disp_fn enum_disp =
        (enum_disp_fn)(void *)nb_proc("user32.dll", "EnumDisplayDevicesA");
    char buf[MAX_PATH];
    SYSTEM_INFO si;
    DWORD mhz;
    ULONGLONG mem = 0;

    if (sysdir == NULL || sysdir(buf, sizeof buf) == 0)
        GetWindowsDirectoryA(buf, sizeof buf);
    info_line("System root", buf);

    GetSystemInfo(&si);
    sprintf(buf, "%lu", (unsigned long)si.dwNumberOfProcessors);
    info_line("Processors", buf);

    if (nb_reg_dword(HKEY_LOCAL_MACHINE, INFO_CPU_KEY, "~MHz", &mhz, 0)) {
        if (mhz >= 1000)
            sprintf(buf, "%lu.%lu GHz", (unsigned long)(mhz / 1000),
                    (unsigned long)((mhz % 1000) / 100));
        else
            sprintf(buf, "%lu MHz", (unsigned long)mhz);
    } else {
        lstrcpyA(buf, "Unknown");
    }
    info_line("Processor speed", buf);

    if (!nb_reg_string(HKEY_LOCAL_MACHINE, INFO_CPU_KEY, "ProcessorNameString", buf,
                       sizeof buf, 0) &&
        !nb_reg_string(HKEY_LOCAL_MACHINE, INFO_CPU_KEY, "Identifier", buf, sizeof buf, 0))
        sprintf(buf, "x86 Family %u", (unsigned)si.wProcessorLevel);
    {
        /* Remove spaces at the start; some processors have them. */
        char *p = buf;
        while (*p == ' ')
            p++;
        info_line("Processor type", p);
    }

    if (memex != NULL) {
        struct info_memex mx;
        memset(&mx, 0, sizeof mx);
        mx.length = sizeof mx;
        if (memex(&mx))
            mem = mx.total_phys;
    }
    if (mem == 0) {
        MEMORYSTATUS ms;
        memset(&ms, 0, sizeof ms);
        ms.dwLength = sizeof ms;
        GlobalMemoryStatus(&ms);
        mem = ms.dwTotalPhys;
    }
    sprintf(buf, "%lu MB", (unsigned long)(mem / (1024ULL * 1024ULL)));
    info_line("Physical memory", buf);

    lstrcpyA(buf, "Unknown");
    if (enum_disp != NULL) {
        struct info_display dd;
        DWORD i;
        for (i = 0; i < 16; i++) {
            memset(&dd, 0, sizeof dd);
            dd.cb = sizeof dd;
            if (!enum_disp(NULL, i, &dd, 0))
                break;
            /* DISPLAY_DEVICE_PRIMARY_DEVICE */
            if (dd.flags & 0x00000004) {
                lstrcpynA(buf, dd.string, sizeof buf);
                break;
            }
        }
    }
    info_line("Video driver", buf);
}

/*
 * Writes a size in bytes as "123.4 GB", "56.7 MB" or "89 KB".
 */
static void info_size(ULONGLONG bytes, char *buf)
{
    if (bytes >= 1024ULL * 1024ULL * 1024ULL)
        sprintf(buf, "%lu.%lu GB", (unsigned long)(bytes >> 30),
                (unsigned long)(((bytes >> 20) & 1023ULL) * 10ULL / 1024ULL));
    else if (bytes >= 1024ULL * 1024ULL)
        sprintf(buf, "%lu.%lu MB", (unsigned long)(bytes >> 20),
                (unsigned long)(((bytes >> 10) & 1023ULL) * 10ULL / 1024ULL));
    else
        sprintf(buf, "%lu KB", (unsigned long)(bytes >> 10));
}

/*
 * Writes the disk volumes: drive, type, file system, label, size, free
 * space and free percentage.
 */
static void info_disks(void)
{
    typedef BOOL(WINAPI * free_ex_fn)(LPCSTR, PULARGE_INTEGER, PULARGE_INTEGER,
                                      PULARGE_INTEGER);
    free_ex_fn free_ex = (free_ex_fn)(void *)nb_proc("kernel32.dll", "GetDiskFreeSpaceExA");
    DWORD drives = GetLogicalDrives();
    UINT old_mode = SetErrorMode(SEM_FAILCRITICALERRORS);
    int i;

    printf("Volume Type       Format     Label                      Size       Free   Free\n");
    for (i = 0; i < 26; i++) {
        char root[4] = {(char)('A' + i), ':', '\\', '\0'};
        char label[MAX_PATH] = "", fs[32] = "", size[24] = "", free_s[24] = "";
        const char *type;
        ULONGLONG total = 0, avail = 0;
        UINT dt;

        if (!(drives & (1UL << i)))
            continue;
        dt = GetDriveTypeA(root);
        switch (dt) {
        case DRIVE_REMOVABLE: type = "Removable"; break;
        case DRIVE_FIXED: type = "Fixed"; break;
        case DRIVE_REMOTE: type = "Remote"; break;
        case DRIVE_CDROM: type = "CD-ROM"; break;
        case DRIVE_RAMDISK: type = "RAM Disk"; break;
        default: type = "Unknown"; break;
        }
        /* Do not touch floppy drives: they are slow and make noise. */
        if (dt == DRIVE_REMOVABLE && i < 2) {
            printf("  %-4s %-10s\n", root, type);
            continue;
        }
        if (!GetVolumeInformationA(root, label, sizeof label, NULL, NULL, NULL, fs,
                                   sizeof fs)) {
            printf("  %-4s %-10s (no media)\n", root, type);
            continue;
        }
        if (free_ex != NULL) {
            ULARGE_INTEGER a, t, f;
            if (free_ex(root, &a, &t, &f)) {
                total = t.QuadPart;
                avail = f.QuadPart;
            }
        } else {
            DWORD spc, bps, freec, totalc;
            if (GetDiskFreeSpaceA(root, &spc, &bps, &freec, &totalc)) {
                total = (ULONGLONG)spc * bps * totalc;
                avail = (ULONGLONG)spc * bps * freec;
            }
        }
        info_size(total, size);
        info_size(avail, free_s);
        printf("  %-4s %-10s %-10s %-20.20s %10s %10s %5lu%%\n", root, type, fs, label,
               size, free_s, total ? (unsigned long)(avail * 100ULL / total) : 0UL);
    }
    SetErrorMode(old_mode);
}

/*
 * Writes the programs in one Uninstall key. view is the registry view.
 */
static void info_software_view(REGSAM view)
{
    HKEY key;
    char sub[256], path[400], name[256], version[64];
    DWORD i, len;

    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, INFO_UNINSTALL, 0, KEY_READ | view, &key) !=
        ERROR_SUCCESS)
        return;
    for (i = 0;; i++) {
        len = sizeof sub;
        if (RegEnumKeyExA(key, i, sub, &len, NULL, NULL, NULL, NULL) != ERROR_SUCCESS)
            break;
        _snprintf(path, sizeof path, "%s\\%s", INFO_UNINSTALL, sub);
        path[sizeof path - 1] = '\0';
        if (!nb_reg_string(HKEY_LOCAL_MACHINE, path, "DisplayName", name, sizeof name, view))
            continue;
        nb_reg_string(HKEY_LOCAL_MACHINE, path, "DisplayVersion", version, sizeof version,
                      view);
        printf("  %-60.60s %s\n", name, version);
    }
    RegCloseKey(key);
}

/*
 * Writes the installed programs. On 64-bit Windows, the applet reads
 * the 64-bit and the 32-bit Uninstall keys.
 */
static void info_software(void)
{
    printf("Installed software:\n");
    if (nb_is_64bit_os()) {
        info_software_view(KEY_WOW64_64KEY);
        info_software_view(KEY_WOW64_32KEY);
    } else {
        info_software_view(0);
    }
}

/*
 * Entry function of the "info" applet.
 */
int nb_applet_info(int argc, char **argv)
{
    struct nb_getopt g;
    BOOL disks = FALSE, software = FALSE;
    char computer[MAX_COMPUTERNAME_LENGTH + 1];
    DWORD len = sizeof computer;
    int c;

    memset(&g, 0, sizeof g);
    while ((c = nb_getopt(argc, argv, "dsh?", &g)) != -1) {
        switch (c) {
        case 'd': disks = TRUE; break;
        case 's': software = TRUE; break;
        default:
            fprintf(stderr, "Usage: info [-d] [-s]\n"
                            "  -d  Show disk volumes.\n"
                            "  -s  Show installed software.\n");
            return c == 'h' ? 0 : 1;
        }
    }
    if (g.index < argc) {
        fprintf(stderr, "info: remote computers are not supported yet\n");
        return 1;
    }
    if (!GetComputerNameA(computer, &len))
        lstrcpyA(computer, "this computer");

    printf("System information for \\\\%s:\n", computer);
    info_uptime();
    info_version();
    info_hardware();
    if (disks) {
        printf("\n");
        info_disks();
    }
    if (software) {
        printf("\n");
        info_software();
    }
    return 0;
}
