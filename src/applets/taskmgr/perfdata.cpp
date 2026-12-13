/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * perfdata.cpp - Disk and network counters for the Performance page of
 * the taskmgr applet.
 *
 * Disks:
 *   - NT family: IOCTL_DISK_PERFORMANCE on each \\.\PhysicalDriveN.
 *     Windows NT 4.0 and 2000 give data only after "diskperf -y".
 *   - Windows 9x: the VFAT statistics in HKEY_DYN_DATA (bytes read and
 *     written per second, all drives together).
 * Network: GetAdaptersInfo and GetIfEntry (IPHLPAPI.DLL, Windows 98,
 * NT 4.0 SP4 and later). Windows 95 shows no network adapters.
 *
 * The file defines its own copies of the structures, because old SDK
 * headers do not have all of them. All functions that Windows 95 does
 * not have are loaded at run time.
 */
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include "../../applet.h"
#include "../../lib/nbutil.h"
#include "perfdata.h"

/* Disk I/O control codes (winioctl.h). */
#define TM_IOCTL_DISK_GET_DRIVE_GEOMETRY 0x00070000
#define TM_IOCTL_DISK_PERFORMANCE 0x00070020
#define TM_IOCTL_STORAGE_GET_DEVICE_NUMBER 0x002D1080
#define TM_IOCTL_STORAGE_QUERY_PROPERTY 0x002D1400

/* DISK_PERFORMANCE. */
struct tm_disk_perf {
    LARGE_INTEGER bytes_read, bytes_written, read_time, write_time, idle_time;
    DWORD read_count, write_count, queue_depth, split_count;
    LARGE_INTEGER query_time;
    DWORD device_number;
    WCHAR manager[8];
};

/* DISK_GEOMETRY. */
struct tm_disk_geometry {
    LARGE_INTEGER cylinders;
    DWORD media_type, tracks_per_cylinder, sectors_per_track, bytes_per_sector;
};

/* STORAGE_DEVICE_NUMBER. */
struct tm_device_number {
    DWORD device_type, device_number, partition_number;
};

/* STORAGE_PROPERTY_QUERY for StorageDeviceProperty. */
struct tm_property_query {
    DWORD property_id, query_type;
    BYTE extra[4];
};

/* The start of STORAGE_DEVICE_DESCRIPTOR. */
struct tm_device_descriptor {
    DWORD version, size;
    BYTE device_type, device_type_modifier, removable, command_queueing;
    DWORD vendor_offset, product_offset, revision_offset, serial_offset;
};

/* MIB_IFROW. */
struct tm_ifrow {
    WCHAR name[256];
    DWORD index, type, mtu, speed, phys_len;
    BYTE phys[8];
    DWORD admin_status, oper_status, last_change;
    DWORD in_octets, in_ucast, in_nucast, in_discards, in_errors, in_unknown;
    DWORD out_octets, out_ucast, out_nucast, out_discards, out_errors, out_qlen;
    DWORD descr_len;
    BYTE descr[256];
};

/* IP_ADDR_STRING. */
struct tm_ip_string {
    struct tm_ip_string *next;
    char address[16], mask[16];
    DWORD context;
};

/* IP_ADAPTER_INFO. */
struct tm_adapter_info {
    struct tm_adapter_info *next;
    DWORD combo_index;
    char name[260];
    char description[132];
    UINT address_length;
    BYTE address[8];
    DWORD index;
    UINT type;
    UINT dhcp_enabled;
    struct tm_ip_string *current;
    struct tm_ip_string ip_list, gateway_list, dhcp_server;
    BOOL have_wins;
    struct tm_ip_string primary_wins, secondary_wins;
    LONG_PTR lease_obtained, lease_expires; /* time_t */
};

typedef DWORD(WINAPI *tm_get_if_entry_fn)(struct tm_ifrow *);
typedef DWORD(WINAPI *tm_get_adapters_fn)(struct tm_adapter_info *, ULONG *);

/*
 * Opens a disk or volume device for I/O control requests only. Returns
 * INVALID_HANDLE_VALUE on error.
 */
static HANDLE tm_open_device(const char *path)
{
    return CreateFileA(path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0,
                       NULL);
}

/*
 * Reads the performance counters of a physical disk. Returns FALSE if
 * the disk gives no counters.
 */
static BOOL tm_disk_counters(DWORD disk, struct tm_disk_perf *perf)
{
    char path[32];
    HANDLE h;
    DWORD got = 0;
    BOOL ok;

    sprintf(path, "\\\\.\\PhysicalDrive%lu", (unsigned long)disk);
    h = tm_open_device(path);
    if (h == INVALID_HANDLE_VALUE)
        return FALSE;
    memset(perf, 0, sizeof *perf);
    ok = DeviceIoControl(h, TM_IOCTL_DISK_PERFORMANCE, NULL, 0, perf, sizeof *perf, &got, NULL);
    CloseHandle(h);
    return ok && got >= offsetof(struct tm_disk_perf, query_time);
}

/*
 * Removes the spaces at the start and at the end of text.
 */
static void tm_trim(char *text)
{
    size_t n, start = 0;
    while (text[start] == ' ')
        start++;
    if (start > 0)
        memmove(text, text + start, strlen(text + start) + 1);
    n = strlen(text);
    while (n > 0 && text[n - 1] == ' ')
        text[--n] = '\0';
}

/*
 * Fills the title, model and size of disk number disk.
 */
static void tm_disk_names(struct tm_res *r, DWORD disk)
{
    char path[32], letters[64];
    HANDLE h;
    DWORD got;
    int d;

    /* The drive letters of the volumes on this disk. */
    letters[0] = '\0';
    for (d = 0; d < 26; d++) {
        char root[4] = {(char)('A' + d), ':', '\\', '\0'};
        struct tm_device_number num;
        UINT type = GetDriveTypeA(root);
        if (type != DRIVE_FIXED && type != DRIVE_REMOVABLE)
            continue;
        sprintf(path, "\\\\.\\%c:", 'A' + d);
        h = tm_open_device(path);
        if (h == INVALID_HANDLE_VALUE)
            continue;
        got = 0;
        if (DeviceIoControl(h, TM_IOCTL_STORAGE_GET_DEVICE_NUMBER, NULL, 0, &num, sizeof num,
                            &got, NULL) &&
            num.device_number == disk && strlen(letters) + 4 < sizeof letters) {
            sprintf(letters + strlen(letters), "%s%c:", letters[0] ? " " : "", 'A' + d);
        }
        CloseHandle(h);
    }
    if (letters[0] != '\0')
        sprintf(r->title, "Disk %lu (%s)", (unsigned long)disk, letters);
    else
        sprintf(r->title, "Disk %lu", (unsigned long)disk);

    sprintf(path, "\\\\.\\PhysicalDrive%lu", (unsigned long)disk);
    h = tm_open_device(path);
    if (h == INVALID_HANDLE_VALUE)
        return;
    {
        struct tm_disk_geometry geo;
        got = 0;
        if (DeviceIoControl(h, TM_IOCTL_DISK_GET_DRIVE_GEOMETRY, NULL, 0, &geo, sizeof geo,
                            &got, NULL))
            r->capacity = (ULONGLONG)geo.cylinders.QuadPart * geo.tracks_per_cylinder *
                          geo.sectors_per_track * geo.bytes_per_sector;
    }
    {
        struct tm_property_query q;
        BYTE buf[1024];
        const struct tm_device_descriptor *dd = (const struct tm_device_descriptor *)buf;
        memset(&q, 0, sizeof q);
        memset(buf, 0, sizeof buf);
        got = 0;
        if (DeviceIoControl(h, TM_IOCTL_STORAGE_QUERY_PROPERTY, &q, sizeof q, buf,
                            sizeof buf - 1, &got, NULL) &&
            got >= sizeof *dd) {
            char model[160];
            model[0] = '\0';
            if (dd->vendor_offset != 0 && dd->vendor_offset < got)
                lstrcpynA(model, (const char *)buf + dd->vendor_offset, 64);
            if (dd->product_offset != 0 && dd->product_offset < got) {
                size_t n = strlen(model);
                if (n > 0 && model[n - 1] != ' ')
                    model[n++] = ' ';
                lstrcpynA(model + n, (const char *)buf + dd->product_offset,
                          (int)(sizeof model - n));
            }
            tm_trim(model);
            lstrcpynA(r->detail, model, sizeof r->detail);
        }
    }
    CloseHandle(h);
}

/*
 * Reads a Windows 9x statistic from HKEY_DYN_DATA. The first call for
 * a statistic starts it. Returns 0 if the statistic is not there.
 */
static DWORD tm_dyn_stat(const char *name, BOOL start)
{
    HKEY key;
    DWORD v = 0, len = sizeof v, type;

    if (start && RegOpenKeyExA(HKEY_DYN_DATA, "PerfStats\\StartStat", 0, KEY_READ, &key) ==
                     ERROR_SUCCESS) {
        RegQueryValueExA(key, name, NULL, &type, (BYTE *)&v, &len);
        RegCloseKey(key);
    }
    if (RegOpenKeyExA(HKEY_DYN_DATA, "PerfStats\\StatData", 0, KEY_READ, &key) !=
        ERROR_SUCCESS)
        return 0;
    len = sizeof v;
    v = 0;
    if (RegQueryValueExA(key, name, NULL, &type, (BYTE *)&v, &len) != ERROR_SUCCESS)
        v = 0;
    RegCloseKey(key);
    return v;
}

/*
 * Returns the name of a network adapter type, as Windows 11 shows it.
 */
static const char *tm_net_title(DWORD type)
{
    switch (type) {
    case 6: return "Ethernet";
    case 71: return "Wi-Fi";
    case 23: return "Dial-up";
    case 243:
    case 244: return "Cellular";
    default: return "Network";
    }
}

/*
 * Returns TRUE if an interface has a connection. Windows Vista and later
 * give IF_OPER_STATUS values (1 = up); older versions give
 * MIB_IF_OPER_STATUS values (4 = connected, 5 = operational).
 */
static BOOL tm_if_up(const struct tm_ifrow *row)
{
    return row->oper_status == 1 || row->oper_status == 4 || row->oper_status == 5;
}

/*
 * Adds one network resource for interface row.
 */
static void tm_add_net(struct tm_res *r, const struct tm_ifrow *row, const char *descr)
{
    memset(r, 0, sizeof *r);
    r->kind = TM_RES_NET;
    r->id = row->index;
    lstrcpynA(r->title, tm_net_title(row->type), sizeof r->title);
    lstrcpynA(r->detail, descr, sizeof r->detail);
    r->capacity = row->speed;
}

/*
 * Finds the connected network adapters. Fills at most max entries of
 * res. Returns the number of entries.
 */
static int tm_net_init(struct tm_res *res, int max)
{
    tm_get_if_entry_fn get_if =
        (tm_get_if_entry_fn)(void *)nb_proc("iphlpapi.dll", "GetIfEntry");
    tm_get_adapters_fn get_adapters =
        (tm_get_adapters_fn)(void *)nb_proc("iphlpapi.dll", "GetAdaptersInfo");
    struct tm_adapter_info *list, *a;
    ULONG size = 0;
    int n = 0, i, ethernet = 0, wifi = 0;

    if (get_if == NULL || get_adapters == NULL || max <= 0)
        return 0;
    if (get_adapters(NULL, &size) != ERROR_BUFFER_OVERFLOW || size == 0)
        return 0;
    list = (struct tm_adapter_info *)nb_alloc(size);
    if (list == NULL)
        return 0;
    if (get_adapters(list, &size) == ERROR_SUCCESS) {
        for (a = list; a != NULL && n < max; a = a->next) {
            struct tm_ifrow row;
            memset(&row, 0, sizeof row);
            row.index = a->index;
            if (get_if(&row) != NO_ERROR || row.type == 24 /* loopback */ || !tm_if_up(&row))
                continue;
            tm_add_net(&res[n], &row, a->description);
            n++;
        }
    }
    nb_free(list);

    /* Number the titles when there is more than one of a type. */
    for (i = 0; i < n; i++) {
        if (strcmp(res[i].title, "Ethernet") == 0)
            ethernet++;
        else if (strcmp(res[i].title, "Wi-Fi") == 0)
            wifi++;
    }
    for (i = 0; i < n; i++) {
        int count = strcmp(res[i].title, "Ethernet") == 0 ? ethernet
                    : strcmp(res[i].title, "Wi-Fi") == 0  ? wifi
                                                          : 0;
        int k, seq = 1;
        if (count < 2)
            continue;
        for (k = 0; k < i; k++)
            if (strncmp(res[k].title, res[i].title, strlen(res[i].title)) == 0)
                seq++;
        sprintf(res[i].title + strlen(res[i].title), " %d", seq);
    }
    return n;
}

/*
 * Finds the physical disks and the connected network adapters. Fills
 * at most max entries of res. Returns the number of entries.
 */
int tm_res_init(struct tm_res *res, int max)
{
    int n = 0;
    DWORD disk;

    if (nb_is_win9x()) {
        /* One disk entry for all drives. */
        if (max > 0) {
            memset(&res[0], 0, sizeof res[0]);
            res[0].kind = TM_RES_DISK;
            res[0].dyn = TRUE;
            lstrcpynA(res[0].title, "Disk", sizeof res[0].title);
            lstrcpynA(res[0].detail, "All drives", sizeof res[0].detail);
            tm_dyn_stat("VFAT\\BReadsSec", TRUE);
            tm_dyn_stat("VFAT\\BWritesSec", TRUE);
            n = 1;
        }
    } else {
        /* At most four disks, so that the cards fit in the window. */
        for (disk = 0; disk < 16 && n < max && n < 4; disk++) {
            struct tm_disk_perf perf;
            if (!tm_disk_counters(disk, &perf))
                continue;
            memset(&res[n], 0, sizeof res[n]);
            res[n].kind = TM_RES_DISK;
            res[n].id = disk;
            tm_disk_names(&res[n], disk);
            n++;
        }
    }
    n += tm_net_init(res + n, max - n);
    return n;
}

/*
 * Adds a value at the end of a history and removes the oldest value.
 * The first value fills the whole history.
 */
static void tm_push(double *hist, double v, BOOL first)
{
    int i;
    if (first) {
        for (i = 0; i < TM_HISTORY; i++)
            hist[i] = v;
        return;
    }
    memmove(hist, hist + 1, (TM_HISTORY - 1) * sizeof(double));
    hist[TM_HISTORY - 1] = v;
}

/*
 * Reads the counters of one disk. Returns FALSE if there are none now.
 */
static BOOL tm_disk_sample(struct tm_res *r, double secs)
{
    struct tm_disk_perf p;
    ULONGLONG rd, wr, idle, query, busy;

    if (r->dyn) {
        r->rate1 = (double)tm_dyn_stat("VFAT\\BReadsSec", FALSE);
        r->rate2 = (double)tm_dyn_stat("VFAT\\BWritesSec", FALSE);
        r->has_active = FALSE;
        return TRUE;
    }
    if (!tm_disk_counters(r->id, &p))
        return FALSE;
    rd = (ULONGLONG)p.bytes_read.QuadPart;
    wr = (ULONGLONG)p.bytes_written.QuadPart;
    idle = (ULONGLONG)p.idle_time.QuadPart;
    query = (ULONGLONG)p.query_time.QuadPart;
    busy = (ULONGLONG)p.read_time.QuadPart + (ULONGLONG)p.write_time.QuadPart;
    if (r->primed && secs > 0.0) {
        r->rate1 = rd >= r->prev1 ? (double)(rd - r->prev1) / secs : 0.0;
        r->rate2 = wr >= r->prev2 ? (double)(wr - r->prev2) / secs : 0.0;
        if (query > r->prev_query && idle >= r->prev_idle && (idle != 0 || r->prev_idle != 0)) {
            /* Windows XP and later: the idle time in 100 ns units. */
            double idle_pct = (double)(idle - r->prev_idle) * 100.0 /
                              (double)(query - r->prev_query);
            r->active = 100.0 - idle_pct;
        } else if (busy >= r->prev_busy) {
            /* Older versions: the time of reads and writes. */
            r->active = (double)(busy - r->prev_busy) / (secs * 100000.0);
        }
        if (r->active < 0.0)
            r->active = 0.0;
        if (r->active > 100.0)
            r->active = 100.0;
        r->has_active = TRUE;
    }
    r->prev1 = rd;
    r->prev2 = wr;
    r->prev_idle = idle;
    r->prev_query = query;
    r->prev_busy = busy;
    return TRUE;
}

/*
 * Reads the counters of one network adapter. Returns FALSE if there
 * are none now.
 */
static BOOL tm_net_sample(struct tm_res *r, double secs)
{
    tm_get_if_entry_fn get_if =
        (tm_get_if_entry_fn)(void *)nb_proc("iphlpapi.dll", "GetIfEntry");
    struct tm_ifrow row;

    if (get_if == NULL)
        return FALSE;
    memset(&row, 0, sizeof row);
    row.index = r->id;
    if (get_if(&row) != NO_ERROR)
        return FALSE;
    if (r->primed && secs > 0.0) {
        /* The counters are 32 bits: the DWORD subtraction handles a wrap. */
        r->rate1 = (double)(DWORD)(row.in_octets - (DWORD)r->prev1) * 8.0 / secs;
        r->rate2 = (double)(DWORD)(row.out_octets - (DWORD)r->prev2) * 8.0 / secs;
    }
    r->prev1 = row.in_octets;
    r->prev2 = row.out_octets;
    r->capacity = row.speed;
    return TRUE;
}

/*
 * Reads the counters of each resource and adds one sample to the
 * histories.
 */
void tm_res_update(struct tm_res *res, int count)
{
    DWORD tick = GetTickCount();
    int i;

    for (i = 0; i < count; i++) {
        struct tm_res *r = &res[i];
        double secs = r->primed ? (double)(tick - r->prev_tick) / 1000.0 : 0.0;
        BOOL first = !r->primed;
        BOOL ok;

        if (r->primed && secs < 0.05)
            continue; /* Too soon for a useful rate. */
        r->rate1 = r->rate2 = 0.0;
        r->active = 0.0;
        ok = r->kind == TM_RES_DISK ? tm_disk_sample(r, secs) : tm_net_sample(r, secs);
        if (!ok)
            r->rate1 = r->rate2 = r->active = 0.0;
        tm_push(r->hist, r->active, first);
        tm_push(r->hist1, r->rate1, first);
        tm_push(r->hist2, r->rate2, first);
        r->prev_tick = tick;
        r->primed = TRUE;
    }
}

/*
 * Returns a round scale maximum: 1, 2 or 5 times a power of ten. The
 * result is not less than floor or any value of the histories a and b.
 */
double tm_res_scale(const double *a, const double *b, double floor)
{
    static const double steps[3] = {1.0, 2.0, 5.0};
    double top = floor, scale;
    int i;

    for (i = 0; i < TM_HISTORY; i++) {
        if (a[i] > top)
            top = a[i];
        if (b != NULL && b[i] > top)
            top = b[i];
    }
    for (scale = 1.0; scale < 1e18; scale *= 10.0)
        for (i = 0; i < 3; i++)
            if (steps[i] * scale >= top)
                return steps[i] * scale;
    return top;
}
