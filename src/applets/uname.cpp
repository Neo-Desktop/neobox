/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * uname.cpp - The "uname" applet. Writes data about the system, as
 * uname does on Linux.
 *
 * Usage: uname [-a] [-s] [-n] [-r] [-v] [-m] [-p] [-i] [-o]
 *   -a  All of the items below, in this order.
 *   -s  The kernel name: "Windows_NT" or "Windows_9x".
 *   -n  The computer name.
 *   -r  The kernel release, for example "10.0.22631".
 *   -v  The kernel version: the product name and the service pack.
 *   -m  The machine: x86_64, i686, aarch64 or the processor family.
 *   -p  The processor name.
 *   -i  The hardware platform, the same as -m.
 *   -o  The operating system: "Windows".
 *
 * Without an option, uname writes the kernel name.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbutil.h"

/*
 * Writes the machine name (the processor architecture of Windows)
 * into buf.
 */
static void un_machine(char *buf)
{
    typedef void(WINAPI * native_fn)(LPSYSTEM_INFO);
    native_fn native = (native_fn)(void *)nb_proc("kernel32.dll", "GetNativeSystemInfo");
    SYSTEM_INFO si;

    memset(&si, 0, sizeof si);
    if (native != NULL)
        native(&si);
    else
        GetSystemInfo(&si);
    switch (si.wProcessorArchitecture) {
    case 9: lstrcpyA(buf, "x86_64"); break;   /* PROCESSOR_ARCHITECTURE_AMD64 */
    case 12: lstrcpyA(buf, "aarch64"); break; /* PROCESSOR_ARCHITECTURE_ARM64 */
    case 6: lstrcpyA(buf, "ia64"); break;
    case 5: lstrcpyA(buf, "arm"); break;
    case 0:
        /* x86: the family gives i386, i486, i586 or i686. */
        sprintf(buf, "i%u86", si.wProcessorLevel >= 3 && si.wProcessorLevel <= 6
                                  ? si.wProcessorLevel
                                  : (si.wProcessorLevel > 6 ? 6 : 3));
        break;
    default: lstrcpyA(buf, "unknown"); break;
    }
}

/*
 * Entry function of the "uname" applet.
 */
int nb_applet_uname(int argc, char **argv)
{
    struct nb_getopt go;
    const struct nb_os *os = nb_os_version();
    BOOL s = FALSE, n = FALSE, r = FALSE, v = FALSE, m = FALSE, p = FALSE, i = FALSE, o = FALSE;
    BOOL bad = FALSE, first = TRUE;
    char buf[256], name[128];
    DWORD size;
    int c;

    memset(&go, 0, sizeof go);
    while ((c = nb_getopt(argc, argv, "asnrvmpio", &go)) != -1) {
        switch (c) {
        case 'a': s = n = r = v = m = p = i = o = TRUE; break;
        case 's': s = TRUE; break;
        case 'n': n = TRUE; break;
        case 'r': r = TRUE; break;
        case 'v': v = TRUE; break;
        case 'm': m = TRUE; break;
        case 'p': p = TRUE; break;
        case 'i': i = TRUE; break;
        case 'o': o = TRUE; break;
        default: bad = TRUE; break;
        }
    }
    if (bad || go.index < argc) {
        fprintf(stderr, "Usage: uname [-asnrvmpio]\n");
        return 2;
    }
    if (!(s || n || r || v || m || p || i || o))
        s = TRUE;

#define UN_PUT(text)                                                                       \
    do {                                                                                   \
        printf("%s%s", first ? "" : " ", (text));                                          \
        first = FALSE;                                                                     \
    } while (0)

    if (s)
        UN_PUT(nb_is_win9x() ? "Windows_9x" : "Windows_NT");
    if (n) {
        size = sizeof name;
        if (!GetComputerNameA(name, &size))
            lstrcpyA(name, "localhost");
        UN_PUT(name);
    }
    if (r) {
        sprintf(buf, "%lu.%lu.%lu", (unsigned long)os->major, (unsigned long)os->minor,
                (unsigned long)os->build);
        UN_PUT(buf);
    }
    if (v) {
        name[0] = '\0';
        if (nb_is_win9x())
            nb_reg_string(HKEY_LOCAL_MACHINE, "SOFTWARE\\Microsoft\\Windows\\CurrentVersion",
                          "ProductName", name, sizeof name, 0);
        else
            nb_reg_string(HKEY_LOCAL_MACHINE, "SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion",
                          "ProductName", name, sizeof name, nb_is_64bit_os() ? 0x0100 : 0);
        sprintf(buf, "%s%s%s", name[0] ? name : "Windows", os->csd[0] ? " " : "", os->csd);
        UN_PUT(buf);
    }
    if (m) {
        un_machine(buf);
        UN_PUT(buf);
    }
    if (p) {
        name[0] = '\0';
        nb_reg_string(HKEY_LOCAL_MACHINE, "HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0",
                      "ProcessorNameString", name, sizeof name, 0);
        if (name[0] == '\0')
            nb_reg_string(HKEY_LOCAL_MACHINE, "HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0",
                          "Identifier", name, sizeof name, 0);
        {
            const char *q = name;
            while (*q == ' ')
                q++;
            UN_PUT(q[0] ? q : "unknown");
        }
    }
    if (i) {
        un_machine(buf);
        UN_PUT(buf);
    }
    if (o)
        UN_PUT("Windows");
#undef UN_PUT
    printf("\n");
    return 0;
}
