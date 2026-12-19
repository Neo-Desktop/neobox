/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * sensors.cpp - The "sensors" applet. Shows the load of the hardware
 * and the temperatures that Windows can read, as "sensors" and "top"
 * do on Linux: the load of each processor core and its clock, the
 * memory and commit load, the busy time and the speed of each disk,
 * the disk temperatures and the ACPI thermal zones.
 *
 * Usage: sensors [-i ms] [-n count] [-f] [-k] [-c]
 *   -i  Measure the load over this number of milliseconds, 100 to
 *       60000. The default is 1000.
 *   -n  Show the data this number of times. The default is 1. 0 means
 *       until CTRL+C.
 *   -f  Show temperatures in degrees Fahrenheit.
 *   -k  Also show the temperature of each processor core and of the
 *       package, from the digital thermal sensor of Intel processors.
 *       This uses the neobox kernel driver (refer to "kdriver").
 *   -c  Write CSV: Sensor, Type, Value, Unit.
 *
 * The sources:
 *   CPU load        NtQuerySystemInformation (NT); the KERNEL\CPUUsage
 *                   counter of HKEY_DYN_DATA (Windows 9x, one value).
 *   CPU clock       CallNtPowerInformation (XP and later).
 *   Memory          GlobalMemoryStatus(Ex).
 *   Disk load       IOCTL_DISK_PERFORMANCE (2000 and later).
 *   Disk temperature  The storage temperature property (Windows 10 and
 *                   later), else S.M.A.R.T. attribute 194 or 190 (needs
 *                   an administrator).
 *   Thermal zones   WMI: Win32_PerfFormattedData_Counters_
 *                   ThermalZoneInformation (Windows 7 and later), else
 *                   MSAcpi_ThermalZoneTemperature (needs an
 *                   administrator).
 *
 * Windows has no standard function for the temperature of the
 * processor cores or for the fan speeds. With -k, the neobox driver
 * reads the core temperatures of Intel processors. Fan speeds need a
 * driver for the sensor chip of the main board. Many computers give the
 * processor temperature through an ACPI thermal zone.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>
#include <winioctl.h>

#include "../applet.h"
#include "../lib/nbkdrv.h"
#include "../lib/nbutil.h"
#include "../lib/nbwmi.h"

#define SN_MAX_CPUS 256
#define SN_MAX_DISKS 16
#define SN_SMART_RCV 0x0007C088UL

/* SYSTEM_PROCESSOR_PERFORMANCE_INFORMATION. */
struct sn_cpu_times {
    LONGLONG idle, kernel, user, dpc, interrupt;
    ULONG interrupts;
};

/* PROCESSOR_POWER_INFORMATION. */
struct sn_power {
    ULONG number, max_mhz, current_mhz, limit_mhz, max_idle, current_idle;
};

typedef LONG(WINAPI *sn_query_fn)(int, PVOID, ULONG, PULONG);
typedef LONG(WINAPI *sn_power_fn)(int, PVOID, ULONG, PVOID, ULONG);

/* The output settings and the first sample of each measurement. */
static struct {
    BOOL csv, fahrenheit;
    struct sn_cpu_times cpu0[SN_MAX_CPUS], cpu1[SN_MAX_CPUS];
    int ncpu;
    DISK_PERFORMANCE disk0[SN_MAX_DISKS], disk1[SN_MAX_DISKS];
    BOOL disk_ok[SN_MAX_DISKS];
    sn_query_fn query;
    int zones;
    struct nb_kdrv kdrv; /* The neobox driver for -k, or a closed device. */
    BOOL kernel;
} sn;

static volatile LONG sn_stop;

/*
 * Console control handler. CTRL+C stops the repeated output.
 */
static BOOL WINAPI sn_ctrl(DWORD type)
{
    if (type == CTRL_C_EVENT || type == CTRL_BREAK_EVENT) {
        sn_stop = 1;
        return TRUE;
    }
    return FALSE;
}

/*
 * Writes one value. In text mode, label and text make one line. In
 * CSV mode, the row is sensor, type, value and unit.
 */
static void sn_out(const char *label, const char *type, const char *value, const char *unit,
                   const char *text)
{
    if (sn.csv) {
        nb_csv_field(label, FALSE);
        nb_csv_field(type, FALSE);
        nb_csv_field(value, FALSE);
        nb_csv_field(unit, TRUE);
    } else {
        printf("  %-20s %s\n", label, text);
    }
}

/*
 * Writes one temperature in degrees Celsius (tenths). Converts it to
 * Fahrenheit if -f is on.
 */
static void sn_temp(const char *label, long tenths_c)
{
    char value[32], text[64];
    long t = sn.fahrenheit ? tenths_c * 9 / 5 + 320 : tenths_c;
    const char *unit = sn.fahrenheit ? "F" : "C";

    sprintf(value, "%s%ld.%ld", t < 0 ? "-" : "", (t < 0 ? -t : t) / 10, (t < 0 ? -t : t) % 10);
    sprintf(text, "%7s %s", value, sn.fahrenheit ? "degrees F" : "degrees C");
    sn_out(label, "temperature", value, unit, text);
}

/*
 * Reads the time counters of the processors into times. Returns the
 * number of processors, or 0 if they are not available.
 */
static int sn_cpu_sample(struct sn_cpu_times *times)
{
    ULONG got = 0;

    if (sn.query == NULL ||
        sn.query(8, times, sizeof(struct sn_cpu_times) * SN_MAX_CPUS, &got) < 0)
        return 0;
    return (int)(got / sizeof(struct sn_cpu_times));
}

/*
 * Returns the load in percent, times 10, of one processor between two
 * samples.
 */
static long sn_cpu_load(const struct sn_cpu_times *a, const struct sn_cpu_times *b)
{
    LONGLONG idle = b->idle - a->idle;
    LONGLONG total = (b->kernel - a->kernel) + (b->user - a->user);

    if (total <= 0)
        return 0;
    if (idle > total)
        idle = total;
    return (long)((total - idle) * 1000 / total);
}

/*
 * Reads the samples of the disk counters into perf and sets disk_ok.
 */
static void sn_disk_sample(DISK_PERFORMANCE *perf, BOOL first)
{
    int i;

    for (i = 0; i < SN_MAX_DISKS; i++) {
        char path[32];
        HANDLE h;
        DWORD got;
        BOOL ok;

        if (!first && !sn.disk_ok[i])
            continue;
        sprintf(path, "\\\\.\\PhysicalDrive%d", i);
        h = CreateFileA(path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0,
                        NULL);
        if (h == INVALID_HANDLE_VALUE) {
            sn.disk_ok[i] = FALSE;
            continue;
        }
        ok = DeviceIoControl(h, IOCTL_DISK_PERFORMANCE, NULL, 0, &perf[i], sizeof perf[i],
                             &got, NULL);
        CloseHandle(h);
        if (first)
            sn.disk_ok[i] = ok;
        else if (!ok)
            sn.disk_ok[i] = FALSE;
    }
}

/*
 * Reads the temperature of disk n through the storage temperature
 * property. Returns TRUE with the value in tenths of degrees C.
 */
static BOOL sn_disk_temp_property(int n, long *tenths)
{
    STORAGE_PROPERTY_QUERY q;
    BYTE buf[512];
    const STORAGE_TEMPERATURE_DATA_DESCRIPTOR *d = (const STORAGE_TEMPERATURE_DATA_DESCRIPTOR *)buf;
    char path[32];
    HANDLE h;
    DWORD got = 0;
    BOOL ok;

    sprintf(path, "\\\\.\\PhysicalDrive%d", n);
    h = CreateFileA(path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE)
        return FALSE;
    memset(&q, 0, sizeof q);
    q.PropertyId = StorageDeviceTemperatureProperty;
    q.QueryType = PropertyStandardQuery;
    memset(buf, 0, sizeof buf);
    ok = DeviceIoControl(h, IOCTL_STORAGE_QUERY_PROPERTY, &q, sizeof q, buf, sizeof buf, &got,
                         NULL);
    CloseHandle(h);
    if (!ok || got < sizeof *d || d->InfoCount == 0)
        return FALSE;
    *tenths = (long)d->TemperatureInfo[0].Temperature * 10;
    return d->TemperatureInfo[0].Temperature > -100 && d->TemperatureInfo[0].Temperature < 200;
}

/*
 * Reads the temperature of disk n from S.M.A.R.T. attribute 194 or
 * 190. This needs an administrator. Returns TRUE with the value in
 * tenths of degrees C.
 */
static BOOL sn_disk_temp_smart(int n, long *tenths)
{
#pragma pack(push, 1)
    struct {
        DWORD size;
        BYTE features, count, number, cyl_low, cyl_high, drive_head, command, reserved;
        BYTE drive, reserved2[3];
        DWORD reserved3[4];
        BYTE buffer[1];
    } in;
    struct {
        DWORD size;
        BYTE driver_error, ide_error, reserved[2];
        DWORD reserved2[2];
        BYTE buffer[512];
    } out;
#pragma pack(pop)
    char path[32];
    HANDLE h;
    DWORD got = 0;
    BOOL ok;
    int i;

    sprintf(path, "\\\\.\\PhysicalDrive%d", n);
    h = CreateFileA(path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                    OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE)
        return FALSE;
    memset(&in, 0, sizeof in);
    memset(&out, 0, sizeof out);
    in.size = 512;
    in.features = 0xD0; /* READ ATTRIBUTES */
    in.count = 1;
    in.number = 1;
    in.cyl_low = 0x4F;
    in.cyl_high = 0xC2;
    in.drive_head = (BYTE)(0xA0 | ((n & 1) << 4));
    in.command = 0xB0; /* SMART */
    in.drive = (BYTE)n;
    ok = DeviceIoControl(h, SN_SMART_RCV, &in, sizeof in - 1, &out, sizeof out, &got, NULL);
    CloseHandle(h);
    if (!ok)
        return FALSE;
    /* 30 attributes of 12 bytes after the 2-byte version. */
    for (i = 0; i < 30; i++) {
        const BYTE *a = out.buffer + 2 + i * 12;
        if (a[0] == 194 || a[0] == 190) {
            BYTE t = a[5];
            if (t > 0 && t < 120) {
                *tenths = (long)t * 10;
                return TRUE;
            }
        }
    }
    return FALSE;
}

/*
 * Receives one ACPI thermal zone of the WMI performance class. The
 * temperature is in kelvin.
 */
static BOOL sn_zone_perf(const char *const *v, void *ctx)
{
    unsigned long k;
    char label[64];

    (void)ctx;
    if (!nb_parse_ulong(v[1], &k) || k == 0)
        return TRUE;
    sprintf(label, "Zone %.50s", v[0]);
    sn_temp(label, (long)k * 10 - 2732);
    sn.zones++;
    return TRUE;
}

/*
 * Receives one ACPI thermal zone of MSAcpi_ThermalZoneTemperature.
 * The temperature is in tenths of kelvin.
 */
static BOOL sn_zone_acpi(const char *const *v, void *ctx)
{
    unsigned long k;
    char label[64];
    const char *name = v[0];

    (void)ctx;
    if (!nb_parse_ulong(v[1], &k) || k == 0)
        return TRUE;
    /* "ACPI\ThermalZone\THM0_0" becomes "THM0_0". */
    if (strrchr(name, '\\') != NULL)
        name = strrchr(name, '\\') + 1;
    sprintf(label, "Zone %.50s", name);
    sn_temp(label, (long)k - 2732);
    sn.zones++;
    return TRUE;
}

/*
 * Shows the ACPI thermal zones.
 */
static void sn_thermal_zones(void)
{
    static const char *const perf_props[] = {"Name", "Temperature"};
    static const char *const acpi_props[] = {"InstanceName", "CurrentTemperature"};

    if (!sn.csv)
        printf("Thermal zones\n");
    sn.zones = 0;
    nb_wmi_query("ROOT\\CIMV2",
                 "SELECT Name, Temperature FROM "
                 "Win32_PerfFormattedData_Counters_ThermalZoneInformation",
                 perf_props, 2, 10000, sn_zone_perf, NULL);
    if (sn.zones == 0)
        nb_wmi_query("ROOT\\WMI",
                     "SELECT InstanceName, CurrentTemperature FROM MSAcpi_ThermalZoneTemperature",
                     acpi_props, 2, 10000, sn_zone_acpi, NULL);
    if (sn.zones == 0 && !sn.csv)
        printf("  (none: this computer gives no ACPI thermal zone, or it needs an "
               "administrator)\n");
}

/*
 * Reads an MSR on one processor through the neobox driver. Returns
 * FALSE if the processor or the driver does not give it.
 */
static BOOL sn_msr(DWORD msr, DWORD cpu, ULONGLONG *value)
{
    struct nbk_msr_in in;
    struct nbk_msr_out out;
    DWORD got = 0;

    in.msr = msr;
    in.cpu = cpu;
    if (nb_kdrv_ioctl(&sn.kdrv, IOCTL_NBK_READ_MSR, &in, sizeof in, &out, sizeof out, &got) !=
            NO_ERROR ||
        got < sizeof out || out.status != 0)
        return FALSE;
    *value = ((ULONGLONG)out.hi << 32) | out.lo;
    return TRUE;
}

/*
 * Shows the package temperature and the temperature of each logical
 * processor, from the digital thermal sensor (IA32_THERM_STATUS and
 * IA32_PACKAGE_THERM_STATUS). The value is TjMax minus the distance
 * that the sensor gives.
 */
static void sn_core_temps(int ncpu)
{
    ULONGLONG v;
    long tjmax = 100;
    char label[32];
    int i, shown = 0;

    if (!sn.csv)
        printf("Processor temperatures (driver)\n");
    /* MSR_TEMPERATURE_TARGET bits 16-23; older processors use 100 C. */
    if (sn_msr(0x1A2, 0, &v) && ((v >> 16) & 0xFF) >= 50)
        tjmax = (long)((v >> 16) & 0xFF);
    if (sn_msr(0x1B1, 0, &v) && (v & 0x80000000ULL)) {
        sn_temp("Package", (tjmax - (long)((v >> 16) & 0x7F)) * 10);
        shown++;
    }
    for (i = 0; i < ncpu && i < 64; i++) {
        if (!sn_msr(0x19C, (DWORD)i, &v) || !(v & 0x80000000ULL))
            continue;
        sprintf(label, "CPU %d", i);
        sn_temp(label, (tjmax - (long)((v >> 16) & 0x7F)) * 10);
        shown++;
    }
    if (shown == 0 && !sn.csv)
        printf("  (none: the processor has no digital thermal sensor that the driver reads)\n");
}

/*
 * Reads the CPU usage counter of Windows 9x over ms milliseconds.
 * Returns the load in percent, or -1.
 */
static long sn_cpu_9x(DWORD ms)
{
    HKEY hk;
    DWORD v = 0, size = sizeof v, type;
    long load = -1;

    if (RegOpenKeyExA(HKEY_DYN_DATA, "PerfStats\\StartStat", 0, KEY_READ, &hk) != ERROR_SUCCESS)
        return -1;
    RegQueryValueExA(hk, "KERNEL\\CPUUsage", NULL, &type, (BYTE *)&v, &size);
    RegCloseKey(hk);
    Sleep(ms);
    if (RegOpenKeyExA(HKEY_DYN_DATA, "PerfStats\\StatData", 0, KEY_READ, &hk) == ERROR_SUCCESS) {
        size = sizeof v;
        if (RegQueryValueExA(hk, "KERNEL\\CPUUsage", NULL, &type, (BYTE *)&v, &size) ==
            ERROR_SUCCESS)
            load = (long)v;
        RegCloseKey(hk);
    }
    if (RegOpenKeyExA(HKEY_DYN_DATA, "PerfStats\\StopStat", 0, KEY_READ, &hk) == ERROR_SUCCESS) {
        size = sizeof v;
        RegQueryValueExA(hk, "KERNEL\\CPUUsage", NULL, &type, (BYTE *)&v, &size);
        RegCloseKey(hk);
    }
    return load;
}

/*
 * Writes a percent value, given in tenths, with a small bar.
 */
static void sn_percent(const char *label, const char *type, long tenths, const char *extra)
{
    char value[16], text[160], bar[21];
    int i, fill = (int)((tenths + 25) / 50);

    if (tenths < 0)
        tenths = 0;
    if (tenths > 1000)
        tenths = 1000;
    for (i = 0; i < 20; i++)
        bar[i] = i < fill ? '#' : '.';
    bar[20] = '\0';
    sprintf(value, "%ld.%ld", tenths / 10, tenths % 10);
    sprintf(text, "%5s%%  [%s]  %s", value, bar, extra);
    sn_out(label, type, value, "%", text);
}

/*
 * Measures and shows all sensors one time. Returns FALSE if CTRL+C
 * stopped the measurement.
 */
static BOOL sn_show(DWORD ms)
{
    sn_power_fn power = (sn_power_fn)(void *)nb_proc("powrprof.dll", "CallNtPowerInformation");
    static struct sn_power pw[SN_MAX_CPUS];
    BOOL have_pw = FALSE;
    char text[128], label[32];
    int n0, n1, i;
    long load9x = -1;

    /* The first samples; then wait; then the second samples. */
    n0 = sn_cpu_sample(sn.cpu0);
    sn_disk_sample(sn.disk0, TRUE);
    if (n0 == 0 && nb_is_win9x()) {
        load9x = sn_cpu_9x(ms);
    } else {
        DWORD waited = 0;
        while (waited < ms && !sn_stop) {
            DWORD step = ms - waited > 100 ? 100 : ms - waited;
            Sleep(step);
            waited += step;
        }
    }
    if (sn_stop)
        return FALSE;
    n1 = sn_cpu_sample(sn.cpu1);
    sn_disk_sample(sn.disk1, FALSE);
    if (power != NULL && n1 > 0 &&
        power(11, NULL, 0, pw, (ULONG)(sizeof(struct sn_power) * (ULONG)n1)) == 0)
        have_pw = TRUE;

    if (!sn.csv)
        printf("CPU\n");
    if (n0 > 0 && n0 == n1) {
        struct sn_cpu_times a, b;
        memset(&a, 0, sizeof a);
        memset(&b, 0, sizeof b);
        for (i = 0; i < n1; i++) {
            a.idle += sn.cpu0[i].idle;
            a.kernel += sn.cpu0[i].kernel;
            a.user += sn.cpu0[i].user;
            b.idle += sn.cpu1[i].idle;
            b.kernel += sn.cpu1[i].kernel;
            b.user += sn.cpu1[i].user;
        }
        sprintf(text, "%d logical processors", n1);
        sn_percent("Total", "load", sn_cpu_load(&a, &b), text);
        for (i = 0; i < n1; i++) {
            sprintf(label, "Core %d", i);
            text[0] = '\0';
            if (have_pw)
                sprintf(text, "%lu / %lu MHz", pw[i].current_mhz, pw[i].max_mhz);
            sn_percent(label, "load", sn_cpu_load(&sn.cpu0[i], &sn.cpu1[i]), text);
            if (have_pw && sn.csv) {
                char v[16];
                sprintf(v, "%lu", pw[i].current_mhz);
                sn_out(label, "clock", v, "MHz", "");
            }
        }
    } else if (load9x >= 0) {
        sn_percent("Total", "load", load9x * 10, "");
    } else if (!sn.csv) {
        printf("  (not available)\n");
    }

    if (!sn.csv)
        printf("Memory\n");
    {
        typedef BOOL(WINAPI * mem_ex_fn)(MEMORYSTATUSEX *);
        mem_ex_fn ex = (mem_ex_fn)(void *)nb_proc("kernel32.dll", "GlobalMemoryStatusEx");
        ULONGLONG total, avail, ctotal, cavail;
        DWORD loadpct;
        char t[32], u[32];
        if (ex != NULL) {
            MEMORYSTATUSEX ms2;
            ms2.dwLength = sizeof ms2;
            ex(&ms2);
            total = ms2.ullTotalPhys;
            avail = ms2.ullAvailPhys;
            ctotal = ms2.ullTotalPageFile;
            cavail = ms2.ullAvailPageFile;
            loadpct = ms2.dwMemoryLoad;
        } else {
            MEMORYSTATUS ms2;
            ms2.dwLength = sizeof ms2;
            GlobalMemoryStatus(&ms2);
            total = ms2.dwTotalPhys;
            avail = ms2.dwAvailPhys;
            ctotal = ms2.dwTotalPageFile;
            cavail = ms2.dwAvailPageFile;
            loadpct = ms2.dwMemoryLoad;
        }
        sprintf(text, "%s MB of %s MB used", nb_format_u64((total - avail) >> 20, u, TRUE),
                nb_format_u64(total >> 20, t, TRUE));
        sn_percent("Physical", "load", total ? (long)((total - avail) * 1000 / total)
                                             : (long)loadpct * 10, text);
        if (ctotal > 0) {
            sprintf(text, "%s MB of %s MB committed",
                    nb_format_u64((ctotal - cavail) >> 20, u, TRUE),
                    nb_format_u64(ctotal >> 20, t, TRUE));
            sn_percent("Commit", "load", (long)((ctotal - cavail) * 1000 / ctotal), text);
        }
    }

    if (!sn.csv)
        printf("Disks\n");
    {
        int shown = 0;
        for (i = 0; i < SN_MAX_DISKS; i++) {
            long tenths;
            if (sn.disk_ok[i]) {
                const DISK_PERFORMANCE *a = &sn.disk0[i], *b = &sn.disk1[i];
                LONGLONG span = b->QueryTime.QuadPart - a->QueryTime.QuadPart;
                LONGLONG idle = b->IdleTime.QuadPart - a->IdleTime.QuadPart;
                LONGLONG rd = b->BytesRead.QuadPart - a->BytesRead.QuadPart;
                LONGLONG wr = b->BytesWritten.QuadPart - a->BytesWritten.QuadPart;
                long busy = 0;
                char r[32], w[32];
                if (span > 0) {
                    if (idle > span)
                        idle = span;
                    busy = (long)((span - idle) * 1000 / span);
                    /* QueryTime is in 100 ns units. */
                    rd = rd * 10000000 / span;
                    wr = wr * 10000000 / span;
                }
                sprintf(label, "Disk %d", i);
                sprintf(text, "read %s KB/s, write %s KB/s",
                        nb_format_u64((ULONGLONG)rd >> 10, r, TRUE),
                        nb_format_u64((ULONGLONG)wr >> 10, w, TRUE));
                sn_percent(label, "busy", busy, text);
                if (sn.csv) {
                    sprintf(r, "%lu", (unsigned long)(rd >> 10));
                    sprintf(w, "%lu", (unsigned long)(wr >> 10));
                    sn_out(label, "read", r, "KB/s", "");
                    sn_out(label, "write", w, "KB/s", "");
                }
                shown++;
            }
            if (sn_disk_temp_property(i, &tenths) || sn_disk_temp_smart(i, &tenths)) {
                sprintf(label, "Disk %d", i);
                sn_temp(label, tenths);
                shown++;
            }
        }
        if (shown == 0 && !sn.csv)
            printf("  (not available)\n");
    }

    sn_thermal_zones();
    if (sn.kernel)
        sn_core_temps(n1 > 0 ? n1 : 1);
    return TRUE;
}

/*
 * Entry function of the "sensors" applet.
 */
int nb_applet_sensors(int argc, char **argv)
{
    struct nb_getopt go;
    unsigned long interval = 1000, count = 1, n, i;
    BOOL bad = FALSE;
    int c;

    memset(&go, 0, sizeof go);
    memset(&sn, 0, sizeof sn);
    while ((c = nb_getopt(argc, argv, "i:n:fkc", &go)) != -1) {
        if (c == 'i' && nb_parse_ulong(go.arg, &n) && n >= 100 && n <= 60000)
            interval = n;
        else if (c == 'n' && nb_parse_ulong(go.arg, &n))
            count = n;
        else if (c == 'f')
            sn.fahrenheit = TRUE;
        else if (c == 'k')
            sn.kernel = TRUE;
        else if (c == 'c')
            sn.csv = TRUE;
        else
            bad = TRUE;
    }
    if (bad || go.index < argc) {
        fprintf(stderr, "Usage: sensors [-i ms] [-n count] [-f] [-k] [-c]\n"
                        "  -i  Measure over this number of milliseconds (default 1000).\n"
                        "  -n  Show the data this number of times (0 = until CTRL+C).\n"
                        "  -f  Show degrees Fahrenheit.\n"
                        "  -k  Also show the core temperatures (neobox driver).\n"
                        "  -c  Write CSV.\n");
        return 2;
    }
    sn.query = (sn_query_fn)(void *)nb_proc("ntdll.dll", "NtQuerySystemInformation");
    if (sn.kernel) {
        DWORD err = nb_kdrv_open(&sn.kdrv);
        if (err != NO_ERROR) {
            nb_kdrv_error("sensors", err);
            return 1;
        }
    }
    sn_stop = 0;
    SetConsoleCtrlHandler(sn_ctrl, TRUE);
    if (sn.csv)
        printf("\"Sensor\",\"Type\",\"Value\",\"Unit\"\n");
    for (i = 0; count == 0 || i < count; i++) {
        if (i > 0 && !sn.csv)
            printf("\n");
        if (!sn_show(interval))
            break;
        fflush(stdout);
    }
    SetConsoleCtrlHandler(sn_ctrl, FALSE);
    if (sn.kernel)
        nb_kdrv_close(&sn.kdrv);
    return 0;
}
