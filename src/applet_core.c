/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * applet_core.c - The basic applets: list, uptime and ver.
 *
 * These applets use only functions that Windows 95 has.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "applet.h"

/*
 * The "list" applet. Writes the name and the summary of each applet,
 * and marks the applets that do not operate on this Windows family.
 */
int nb_applet_list(int argc, char **argv)
{
    const struct nb_applet *a;
    unsigned family = nb_is_win9x() ? NB_OS_9X : NB_OS_NT;

    (void)argc;
    (void)argv;
    for (a = nb_applets; a->name != NULL; a++) {
        printf("%-12s %s%s\n", a->name, a->summary,
               (a->os & family) ? "" : " (not on this Windows)");
    }
    return 0;
}

/*
 * The "uptime" applet. Writes the time since Windows started.
 *
 * GetTickCount is in every Win32 version. Its value goes back to zero
 * after 49.7 days. On Vista and later, the applet uses GetTickCount64,
 * which it finds at run time, so that the program also starts on
 * Windows versions that do not have it.
 */
int nb_applet_uptime(int argc, char **argv)
{
    typedef ULONGLONG(WINAPI * tick64_fn)(void);
    tick64_fn tick64;
    ULONGLONG ms;
    unsigned long days, hours, mins, secs;

    (void)argc;
    (void)argv;
    tick64 = (tick64_fn)(void *)GetProcAddress(GetModuleHandleA("kernel32.dll"),
                                               "GetTickCount64");
    ms = tick64 != NULL ? tick64() : (ULONGLONG)GetTickCount();

    secs = (unsigned long)(ms / 1000ULL);
    days = secs / 86400UL;
    hours = (secs / 3600UL) % 24UL;
    mins = (secs / 60UL) % 60UL;
    secs = secs % 60UL;
    printf("up %lu days, %02lu:%02lu:%02lu\n", days, hours, mins, secs);
    return 0;
}

/*
 * Returns a name for the Windows version in vi.
 */
static const char *nb_version_name(const OSVERSIONINFOA *vi)
{
    DWORD maj = vi->dwMajorVersion;
    DWORD min = vi->dwMinorVersion;

    if (vi->dwPlatformId == VER_PLATFORM_WIN32s)
        return "Win32s";
    if (vi->dwPlatformId == VER_PLATFORM_WIN32_WINDOWS) {
        if (min < 10)
            return "Windows 95";
        if (min < 90)
            return "Windows 98";
        return "Windows ME";
    }
    if (maj < 4)
        return "Windows NT 3.x";
    if (maj == 4)
        return "Windows NT 4.0";
    if (maj == 5 && min == 0)
        return "Windows 2000";
    if (maj == 5)
        return "Windows XP or Server 2003";
    if (maj == 6 && min == 0)
        return "Windows Vista or Server 2008";
    if (maj == 6 && min == 1)
        return "Windows 7 or Server 2008 R2";
    if (maj == 6 && min == 2)
        return "Windows 8 or later (no manifest)";
    if (maj == 6)
        return "Windows 8.1 or Server 2012 R2";
    return "Windows 10 or later";
}

/*
 * The "ver" applet. Writes the name, the version numbers and the
 * service pack of Windows.
 *
 * Windows 8.1 and later report version 6.2 to a program without a
 * compatibility manifest. Thus the applet first asks RtlGetVersion in
 * ntdll.dll, which gives the true version on NT. Windows 9x does not
 * have this function, so the applet then uses GetVersionExA.
 */
int nb_applet_ver(int argc, char **argv)
{
    typedef LONG(WINAPI * rtl_ver_fn)(OSVERSIONINFOA *);
    OSVERSIONINFOA vi;
    HMODULE ntdll;
    BOOL ok = FALSE;

    (void)argc;
    (void)argv;
    memset(&vi, 0, sizeof vi);
    vi.dwOSVersionInfoSize = sizeof vi;

    ntdll = GetModuleHandleA("ntdll.dll");
    if (ntdll != NULL) {
        /* RtlGetVersion fills an OSVERSIONINFOW. The numbers are at the
         * same offsets in OSVERSIONINFOA. The applet does not read the
         * service pack text from this result. */
        OSVERSIONINFOW wvi;
        rtl_ver_fn rtl = (rtl_ver_fn)(void *)GetProcAddress(ntdll, "RtlGetVersion");
        if (rtl != NULL) {
            memset(&wvi, 0, sizeof wvi);
            wvi.dwOSVersionInfoSize = sizeof wvi;
            if (rtl((OSVERSIONINFOA *)(void *)&wvi) == 0) {
                vi.dwMajorVersion = wvi.dwMajorVersion;
                vi.dwMinorVersion = wvi.dwMinorVersion;
                vi.dwBuildNumber = wvi.dwBuildNumber;
                vi.dwPlatformId = wvi.dwPlatformId;
                ok = TRUE;
            }
        }
    }
    if (!ok && !GetVersionExA(&vi)) {
        fprintf(stderr, "ver: GetVersionEx failed (error %lu)\n",
                (unsigned long)GetLastError());
        return 1;
    }
    if (ok) {
        /* Get the service pack text from GetVersionExA. */
        OSVERSIONINFOA sp;
        memset(&sp, 0, sizeof sp);
        sp.dwOSVersionInfoSize = sizeof sp;
        if (GetVersionExA(&sp))
            memcpy(vi.szCSDVersion, sp.szCSDVersion, sizeof vi.szCSDVersion);
    }

    /* On 9x, the high word of dwBuildNumber has the version numbers. */
    if (vi.dwPlatformId == VER_PLATFORM_WIN32_WINDOWS)
        vi.dwBuildNumber &= 0xFFFF;

    printf("%s [Version %lu.%lu.%lu] %s\n", nb_version_name(&vi),
           (unsigned long)vi.dwMajorVersion, (unsigned long)vi.dwMinorVersion,
           (unsigned long)vi.dwBuildNumber, vi.szCSDVersion);
    return 0;
}
