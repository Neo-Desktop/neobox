/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * bsod.cpp - The "bsod" applet. Shows the crashes (blue screens) that
 * Windows saved as dump files.
 *
 * The functions are the same as those of BlueScreenView, without the
 * stack analysis.
 *
 * Usage: bsod [-c] [file | directory ...]
 *   -c  Write CSV.
 * Without a file, the applet reads %SystemRoot%\Minidump\*.dmp and
 * %SystemRoot%\MEMORY.DMP.
 *
 * For each dump, the applet shows the crash time, the bug check code
 * and its name, the four parameters, the processor count and the
 * Windows version. It reads the header of 32-bit ("PAGEDUMP") and
 * 64-bit ("PAGEDU64") kernel dumps. Reading the dump folder needs
 * administrator rights.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbutil.h"

/* Offsets in the 32-bit dump header (4096 bytes). */
#define BD32_MAJOR 0x08
#define BD32_MINOR 0x0C
#define BD32_MACHINE 0x20
#define BD32_NPROC 0x24
#define BD32_CODE 0x28
#define BD32_PARAM 0x2C
#define BD32_DUMPTYPE 0xF88
#define BD32_TIME 0xFC0

/* Offsets in the 64-bit dump header (8192 bytes). */
#define BD64_MAJOR 0x08
#define BD64_MINOR 0x0C
#define BD64_MACHINE 0x30
#define BD64_NPROC 0x34
#define BD64_CODE 0x38
#define BD64_PARAM 0x40
#define BD64_DUMPTYPE 0xF98
#define BD64_TIME 0xFA8

/* The data of one dump. */
struct bd_dump {
    BOOL is64;
    DWORD major, minor, machine, nproc, code, dump_type;
    ULONGLONG param[4];
    FILETIME time;
};

/* The names of common bug check codes. */
static const struct {
    DWORD code;
    const char *name;
} bd_names[] = {
    {0x0000000A, "IRQL_NOT_LESS_OR_EQUAL"},
    {0x0000001A, "MEMORY_MANAGEMENT"},
    {0x0000001E, "KMODE_EXCEPTION_NOT_HANDLED"},
    {0x00000024, "NTFS_FILE_SYSTEM"},
    {0x0000003B, "SYSTEM_SERVICE_EXCEPTION"},
    {0x00000050, "PAGE_FAULT_IN_NONPAGED_AREA"},
    {0x0000007A, "KERNEL_DATA_INPAGE_ERROR"},
    {0x0000007B, "INACCESSIBLE_BOOT_DEVICE"},
    {0x0000007E, "SYSTEM_THREAD_EXCEPTION_NOT_HANDLED"},
    {0x0000007F, "UNEXPECTED_KERNEL_MODE_TRAP"},
    {0x0000008E, "KERNEL_MODE_EXCEPTION_NOT_HANDLED"},
    {0x0000009F, "DRIVER_POWER_STATE_FAILURE"},
    {0x000000BE, "ATTEMPTED_WRITE_TO_READONLY_MEMORY"},
    {0x000000C2, "BAD_POOL_CALLER"},
    {0x000000C5, "DRIVER_CORRUPTED_EXPOOL"},
    {0x000000D1, "DRIVER_IRQL_NOT_LESS_OR_EQUAL"},
    {0x000000EA, "THREAD_STUCK_IN_DEVICE_DRIVER"},
    {0x000000EF, "CRITICAL_PROCESS_DIED"},
    {0x000000F4, "CRITICAL_OBJECT_TERMINATION"},
    {0x00000101, "CLOCK_WATCHDOG_TIMEOUT"},
    {0x00000116, "VIDEO_TDR_FAILURE"},
    {0x00000124, "WHEA_UNCORRECTABLE_ERROR"},
    {0x00000133, "DPC_WATCHDOG_VIOLATION"},
    {0x00000139, "KERNEL_SECURITY_CHECK_FAILURE"},
    {0x00000154, "UNEXPECTED_STORE_EXCEPTION"},
    {0x000001A5, "ACPI_BIOS_ERROR (Windows 10)"},
    {0x000000E2, "MANUALLY_INITIATED_CRASH"},
    {0xDEADDEAD, "MANUALLY_INITIATED_CRASH1"},
};

/* Options of the applet. */
struct bd_opts {
    BOOL csv;
    unsigned long count;
};

/*
 * Writes the usage text to standard error.
 */
static void bd_usage(void)
{
    fprintf(stderr, "Usage: bsod [-c] [file | directory ...]\n"
                    "  -c  Write CSV.\n");
}

/*
 * Returns the name of a bug check code, or "" if the applet does not
 * know it.
 */
static const char *bd_name(DWORD code)
{
    size_t i;
    /* Codes with 0x10000000 set are the same crash with more data. */
    DWORD base = code & ~0x10000000UL;
    for (i = 0; i < sizeof bd_names / sizeof bd_names[0]; i++)
        if (bd_names[i].code == code || bd_names[i].code == base)
            return bd_names[i].name;
    return "";
}

/*
 * Reads a little-endian 32-bit value at off of buf.
 */
static DWORD bd_u32(const BYTE *buf, DWORD off)
{
    return (DWORD)buf[off] | ((DWORD)buf[off + 1] << 8) | ((DWORD)buf[off + 2] << 16) |
           ((DWORD)buf[off + 3] << 24);
}

/*
 * Reads a little-endian 64-bit value at off of buf.
 */
static ULONGLONG bd_u64(const BYTE *buf, DWORD off)
{
    return (ULONGLONG)bd_u32(buf, off) | ((ULONGLONG)bd_u32(buf, off + 4) << 32);
}

/*
 * Reads the header of a dump file into d. Returns FALSE if the file is
 * not a kernel dump.
 */
static BOOL bd_read(const char *path, struct bd_dump *d)
{
    BYTE buf[8192];
    DWORD got = 0;
    HANDLE h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                           OPEN_EXISTING, 0, NULL);
    ULONGLONG t;
    int i;

    if (h == INVALID_HANDLE_VALUE)
        return FALSE;
    memset(buf, 0, sizeof buf);
    ReadFile(h, buf, sizeof buf, &got, NULL);
    CloseHandle(h);
    memset(d, 0, sizeof *d);
    if (got >= 4096 && memcmp(buf, "PAGEDUMP", 8) == 0) {
        d->major = bd_u32(buf, BD32_MAJOR);
        d->minor = bd_u32(buf, BD32_MINOR);
        d->machine = bd_u32(buf, BD32_MACHINE);
        d->nproc = bd_u32(buf, BD32_NPROC);
        d->code = bd_u32(buf, BD32_CODE);
        for (i = 0; i < 4; i++)
            d->param[i] = bd_u32(buf, BD32_PARAM + (DWORD)i * 4);
        d->dump_type = bd_u32(buf, BD32_DUMPTYPE);
        t = bd_u64(buf, BD32_TIME);
    } else if (got >= 8192 && memcmp(buf, "PAGEDU64", 8) == 0) {
        d->is64 = TRUE;
        d->major = bd_u32(buf, BD64_MAJOR);
        d->minor = bd_u32(buf, BD64_MINOR);
        d->machine = bd_u32(buf, BD64_MACHINE);
        d->nproc = bd_u32(buf, BD64_NPROC);
        d->code = bd_u32(buf, BD64_CODE);
        for (i = 0; i < 4; i++)
            d->param[i] = bd_u64(buf, BD64_PARAM + (DWORD)i * 8);
        d->dump_type = bd_u32(buf, BD64_DUMPTYPE);
        t = bd_u64(buf, BD64_TIME);
    } else {
        return FALSE;
    }
    d->time.dwLowDateTime = (DWORD)t;
    d->time.dwHighDateTime = (DWORD)(t >> 32);
    return TRUE;
}

/*
 * Writes a CSV field: in quotes, with each quote doubled.
 */
static void bd_csv(const char *text, BOOL last)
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
 * Writes a 64-bit value as hexadecimal into buf: 8 digits for a 32-bit
 * dump, 16 digits for a 64-bit dump.
 */
static void bd_hex(ULONGLONG v, BOOL is64, char *buf)
{
    if (is64)
        sprintf(buf, "%08lx%08lx", (unsigned long)(v >> 32), (unsigned long)v);
    else
        sprintf(buf, "%08lx", (unsigned long)v);
}

/*
 * Shows one dump file. Returns FALSE if it is not a kernel dump.
 */
static BOOL bd_show(struct bd_opts *o, const char *path)
{
    struct bd_dump d;
    char when[64], code[16], params[4][24], version[32];
    int i;

    if (!bd_read(path, &d))
        return FALSE;
    o->count++;
    /* Windows writes the crash time in UTC. A time before 1980 is not
     * plausible: the header layout is then not the one of the applet. */
    if (d.time.dwHighDateTime >= 0x01A8E79F) {
        FILETIME local;
        FileTimeToLocalFileTime(&d.time, &local);
        nb_format_filetime(&local, when);
    } else {
        lstrcpyA(when, "-");
    }
    sprintf(code, "0x%08lx", (unsigned long)d.code);
    for (i = 0; i < 4; i++)
        bd_hex(d.param[i], d.is64, params[i]);
    /* MajorVersion is 0xF for a free build, 0xC for a checked build;
     * MinorVersion is the build number. */
    sprintf(version, "%s build %lu", d.major == 0xC ? "Checked" : "Free",
            (unsigned long)d.minor);
    if (o->csv) {
        bd_csv(path, FALSE);
        bd_csv(when, FALSE);
        bd_csv(code, FALSE);
        bd_csv(bd_name(d.code), FALSE);
        for (i = 0; i < 4; i++)
            bd_csv(params[i], FALSE);
        {
            char n[16];
            sprintf(n, "%lu", (unsigned long)d.nproc);
            bd_csv(n, FALSE);
        }
        bd_csv(d.is64 ? "x64" : "x86", FALSE);
        bd_csv(version, TRUE);
        return TRUE;
    }
    printf("%s\n", path);
    printf("  Crash time:   %s\n", when);
    printf("  Bug check:    %s %s\n", code, bd_name(d.code));
    printf("  Parameters:   %s %s %s %s\n", params[0], params[1], params[2], params[3]);
    printf("  Processors:   %lu (%s)\n", (unsigned long)d.nproc, d.is64 ? "x64" : "x86");
    printf("  Windows:      %s\n\n", version);
    return TRUE;
}

/*
 * Shows all .dmp files in a directory.
 */
static void bd_directory(struct bd_opts *o, const char *dir)
{
    char pattern[MAX_PATH + 8], path[MAX_PATH * 2];
    WIN32_FIND_DATAA fd;
    HANDLE f;

    if (strlen(dir) + 8 > MAX_PATH)
        return;
    sprintf(pattern, "%s\\*.dmp", dir);
    f = FindFirstFileA(pattern, &fd);
    if (f == INVALID_HANDLE_VALUE)
        return;
    do {
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
            continue;
        sprintf(path, "%s\\%s", dir, fd.cFileName);
        bd_show(o, path);
    } while (FindNextFileA(f, &fd));
    FindClose(f);
}

/*
 * Entry function of the "bsod" applet.
 */
int nb_applet_bsod(int argc, char **argv)
{
    struct bd_opts o;
    struct nb_getopt st;
    int c, i, rc = 0;

    memset(&o, 0, sizeof o);
    memset(&st, 0, sizeof st);
    while ((c = nb_getopt(argc, argv, "c", &st)) != -1) {
        if (c == 'c') {
            o.csv = TRUE;
        } else {
            bd_usage();
            return 2;
        }
    }
    if (o.csv)
        printf("Dump File,Crash Time,Bug Check Code,Bug Check String,Parameter 1,"
               "Parameter 2,Parameter 3,Parameter 4,Processors,Architecture,Version\n");
    if (st.index < argc) {
        for (i = st.index; i < argc; i++) {
            DWORD attr = GetFileAttributesA(argv[i]);
            if (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY)) {
                bd_directory(&o, argv[i]);
            } else if (!bd_show(&o, argv[i])) {
                fprintf(stderr, "bsod: %s: not a kernel dump file\n", argv[i]);
                rc = 1;
            }
        }
    } else {
        char win[MAX_PATH], path[MAX_PATH + 16];
        UINT n = GetWindowsDirectoryA(win, MAX_PATH);
        if (n == 0 || n >= MAX_PATH)
            return 1;
        sprintf(path, "%s\\Minidump", win);
        bd_directory(&o, path);
        sprintf(path, "%s\\MEMORY.DMP", win);
        if (GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES)
            bd_show(&o, path);
    }
    if (!o.csv)
        printf("%lu crash dumps.\n", o.count);
    return rc;
}
