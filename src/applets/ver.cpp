/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * ver.cpp - The "ver" applet. Writes the Windows version.
 */
#include <stdio.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbutil.h"

/*
 * Returns a name for the Windows version in os.
 */
static const char *nb_version_name(const struct nb_os *os)
{
    DWORD maj = os->major;
    DWORD min = os->minor;

    if (os->platform == VER_PLATFORM_WIN32s)
        return "Win32s";
    if (os->platform == VER_PLATFORM_WIN32_WINDOWS) {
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
        return "Windows 8 or Server 2012";
    if (maj == 6)
        return "Windows 8.1 or Server 2012 R2";
    if (os->build >= 22000)
        return "Windows 11 or later";
    return "Windows 10";
}

/*
 * Entry function of the "ver" applet. Writes the name, the version
 * numbers and the service pack of Windows.
 */
int nb_applet_ver(int argc, char **argv)
{
    const struct nb_os *os = nb_os_version();

    (void)argc;
    (void)argv;
    printf("%s [Version %lu.%lu.%lu] %s\n", nb_version_name(os),
           (unsigned long)os->major, (unsigned long)os->minor,
           (unsigned long)os->build, os->csd);
    return 0;
}
