/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * monitors.cpp - The "monitors" applet. Shows the data of the monitors
 * from their EDID.
 *
 * The functions are the same as those of MonitorInfoView.
 *
 * Usage: monitors [-c] [-f file]
 *        monitors -l [-c]
 *   -c  Write CSV.
 *   -l  Show the monitors that Windows uses now, with their areas.
 *   -f  Read the EDID from a file (128 bytes or more), not from the
 *       registry.
 *
 * Windows keeps the EDID of each monitor that it found in the
 * registry, under "SYSTEM\CurrentControlSet\Enum\DISPLAY" (NT family)
 * or "Enum\MONITOR" (Windows 98 and Me). A monitor is "active" if the
 * registry shows that it is connected now.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbmonitor.h"
#include "../lib/nbutil.h"

#define MN_EDID_SIZE 128

/* The data of one EDID. */
struct mn_info {
    char maker[4];         /* Three-letter manufacturer ID. */
    unsigned product;      /* Product code. */
    unsigned long serial;  /* Serial number from the header. */
    char name[16];         /* Monitor name descriptor. */
    char serial_text[16];  /* Serial number descriptor. */
    unsigned week, year;   /* Manufacture date. Week 255 is a model year. */
    unsigned ver, rev;     /* EDID version. */
    unsigned width_cm, height_cm;
    unsigned hres, vres;   /* Resolution of the first detailed timing. */
    BOOL digital;
    BOOL checksum_ok;
};

/* The options of one run. */
struct mn_opts {
    BOOL csv;
    unsigned long shown;
};

/*
 * Returns the integer square root of v.
 */
static unsigned long mn_isqrt(unsigned long v)
{
    unsigned long r = 0, bit = 1UL << 30;

    while (bit > v)
        bit >>= 2;
    while (bit != 0) {
        if (v >= r + bit) {
            v -= r + bit;
            r = (r >> 1) + bit;
        } else {
            r >>= 1;
        }
        bit >>= 2;
    }
    return r;
}

/*
 * Copies the text of a display descriptor (bytes 5 to 17) into out.
 * The text ends at a line feed. Removes the spaces at the end.
 */
static void mn_text(const unsigned char *d, char *out)
{
    int i, n = 0;

    for (i = 5; i < 18 && d[i] != 0x0A && d[i] != 0; i++)
        out[n++] = (d[i] >= 0x20 && d[i] < 0x7F) ? (char)d[i] : '?';
    while (n > 0 && out[n - 1] == ' ')
        n--;
    out[n] = '\0';
}

/*
 * Reads the fields of an EDID block e (128 bytes) into *m. Returns
 * FALSE if the block does not start with the EDID header.
 */
static BOOL mn_parse(const unsigned char *e, struct mn_info *m)
{
    static const unsigned char header[8] = {0, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0};
    unsigned id, sum = 0;
    int i;

    memset(m, 0, sizeof *m);
    if (memcmp(e, header, 8) != 0)
        return FALSE;
    for (i = 0; i < MN_EDID_SIZE; i++)
        sum += e[i];
    m->checksum_ok = (sum & 0xFF) == 0;
    id = ((unsigned)e[8] << 8) | e[9];
    m->maker[0] = (char)('A' - 1 + ((id >> 10) & 0x1F));
    m->maker[1] = (char)('A' - 1 + ((id >> 5) & 0x1F));
    m->maker[2] = (char)('A' - 1 + (id & 0x1F));
    m->maker[3] = '\0';
    m->product = e[10] | ((unsigned)e[11] << 8);
    m->serial = e[12] | ((unsigned long)e[13] << 8) | ((unsigned long)e[14] << 16) |
                ((unsigned long)e[15] << 24);
    m->week = e[16];
    m->year = 1990U + e[17];
    m->ver = e[18];
    m->rev = e[19];
    m->digital = (e[20] & 0x80) != 0;
    m->width_cm = e[21];
    m->height_cm = e[22];
    for (i = 54; i < 126; i += 18) {
        const unsigned char *d = e + i;
        if (d[0] != 0 || d[1] != 0) {
            if (m->hres == 0) {
                m->hres = d[2] | ((unsigned)(d[4] >> 4) << 8);
                m->vres = d[5] | ((unsigned)(d[7] >> 4) << 8);
            }
        } else if (d[3] == 0xFC) {
            mn_text(d, m->name);
        } else if (d[3] == 0xFF) {
            mn_text(d, m->serial_text);
        }
    }
    return TRUE;
}

/*
 * Writes the data of one monitor. key is the registry key or file
 * name. active is "Yes", "No" or "".
 */
static void mn_show(struct mn_opts *o, const struct mn_info *m, const char *key, const char *active)
{
    char id[16], made[32], ver[16], size[48] = "", res[32] = "", serial[32];

    wsprintfA(id, "%s%04X", m->maker, m->product);
    if (m->week == 255)
        wsprintfA(made, "%u (model year)", m->year);
    else if (m->week != 0)
        wsprintfA(made, "week %u, %u", m->week, m->year);
    else
        wsprintfA(made, "%u", m->year);
    wsprintfA(ver, "%u.%u", m->ver, m->rev);
    if (m->width_cm != 0 && m->height_cm != 0) {
        unsigned long d2 = (unsigned long)m->width_cm * m->width_cm +
                           (unsigned long)m->height_cm * m->height_cm;
        unsigned long tenths = mn_isqrt(d2 * 100) * 100 / 254;
        wsprintfA(size, "%u x %u cm, %lu.%lu inch", m->width_cm, m->height_cm, tenths / 10,
                  tenths % 10);
    }
    if (m->hres != 0)
        wsprintfA(res, "%u x %u", m->hres, m->vres);
    if (m->serial_text[0] != '\0')
        lstrcpyA(serial, m->serial_text);
    else
        wsprintfA(serial, "%lu", m->serial);
    if (o->csv) {
        nb_csv_field(m->name, FALSE);
        nb_csv_field(id, FALSE);
        nb_csv_field(serial, FALSE);
        nb_csv_field(made, FALSE);
        nb_csv_field(ver, FALSE);
        nb_csv_field(size, FALSE);
        nb_csv_field(res, FALSE);
        nb_csv_field(m->digital ? "Digital" : "Analog", FALSE);
        nb_csv_field(active, FALSE);
        nb_csv_field(key, TRUE);
    } else {
        printf("%s\n", m->name[0] != '\0' ? m->name : "(no name)");
        printf("    Monitor ID:      %s\n", id);
        printf("    Serial number:   %s\n", serial);
        printf("    Manufactured:    %s\n", made);
        printf("    EDID version:    %s%s\n", ver, m->checksum_ok ? "" : " (bad checksum)");
        if (size[0] != '\0')
            printf("    Image size:      %s\n", size);
        if (res[0] != '\0')
            printf("    Max. resolution: %s\n", res);
        printf("    Input:           %s\n", m->digital ? "Digital" : "Analog");
        if (active[0] != '\0')
            printf("    Active:          %s\n", active);
        printf("    Source:          %s\n\n", key);
    }
    o->shown++;
}

/*
 * Reads the EDID value of the subkey edid_sub of the instance key path
 * (under HKLM). Shows the monitor if the value is correct. active is
 * "Yes", "No" or "".
 */
static void mn_reg_edid(struct mn_opts *o, const char *path, const char *edid_sub,
                        const char *active)
{
    unsigned char e[256];
    struct mn_info m;
    char full[512];
    DWORD type, len = sizeof e;
    HKEY hk;

    if (lstrlenA(path) + lstrlenA(edid_sub) + 2 > (int)sizeof full)
        return;
    if (edid_sub[0] != '\0')
        wsprintfA(full, "%s\\%s", path, edid_sub);
    else
        lstrcpyA(full, path);
    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, full, 0, KEY_READ, &hk) != ERROR_SUCCESS)
        return;
    if (RegQueryValueExA(hk, "EDID", NULL, &type, e, &len) == ERROR_SUCCESS &&
        len >= MN_EDID_SIZE && mn_parse(e, &m)) {
        char key[560];
        wsprintfA(key, "HKLM\\%s", path);
        mn_show(o, &m, key, active);
    }
    RegCloseKey(hk);
}

/*
 * Walks the two levels (model and instance) under the key base and
 * shows each EDID. edid_sub is the subkey of an instance that has the
 * EDID value, or "".
 */
static void mn_walk(struct mn_opts *o, const char *base, const char *edid_sub)
{
    HKEY hb;
    DWORD i, j;

    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, base, 0, KEY_READ, &hb) != ERROR_SUCCESS)
        return;
    for (i = 0;; i++) {
        char model[128], mpath[256];
        DWORD len = sizeof model;
        HKEY hm;
        if (RegEnumKeyExA(hb, i, model, &len, NULL, NULL, NULL, NULL) != ERROR_SUCCESS)
            break;
        wsprintfA(mpath, "%s\\%s", base, model);
        if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, mpath, 0, KEY_READ, &hm) != ERROR_SUCCESS)
            continue;
        for (j = 0;; j++) {
            char inst[128], ipath[400];
            const char *active = "";
            HKEY hc;
            len = sizeof inst;
            if (RegEnumKeyExA(hm, j, inst, &len, NULL, NULL, NULL, NULL) != ERROR_SUCCESS)
                break;
            wsprintfA(ipath, "%s\\%s", mpath, inst);
            if (edid_sub[0] != '\0') {
                char cpath[420];
                wsprintfA(cpath, "%s\\Control", ipath);
                if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, cpath, 0, KEY_READ, &hc) == ERROR_SUCCESS) {
                    active = "Yes";
                    RegCloseKey(hc);
                } else {
                    active = "No";
                }
            }
            mn_reg_edid(o, ipath, edid_sub, active);
        }
        RegCloseKey(hm);
    }
    RegCloseKey(hb);
}

/*
 * Reads an EDID file and shows the monitor. Returns 0, or 1 if the file
 * is not a correct EDID.
 */
static int mn_file(struct mn_opts *o, const char *path)
{
    unsigned char e[MN_EDID_SIZE];
    struct mn_info m;
    DWORD got = 0;
    HANDLE h;

    h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        nb_win_error("monitors", path, GetLastError());
        return 1;
    }
    if (!ReadFile(h, e, sizeof e, &got, NULL) || got < sizeof e || !mn_parse(e, &m)) {
        CloseHandle(h);
        fprintf(stderr, "monitors: %s is not a correct EDID\n", path);
        return 1;
    }
    CloseHandle(h);
    mn_show(o, &m, path, "");
    return 0;
}

/*
 * Shows the monitors that Windows uses now: the device name, the area
 * and the work area. Returns 0.
 */
static int mn_list(const struct mn_opts *o)
{
    struct nb_monitor m[NB_MAX_MONITORS];
    int i, n = nb_monitors(m, NB_MAX_MONITORS);

    if (o->csv)
        printf("\"Number\",\"Device\",\"Primary\",\"Left\",\"Top\",\"Width\",\"Height\","
               "\"Work left\",\"Work top\",\"Work width\",\"Work height\"\n");
    for (i = 0; i < n; i++) {
        const RECT *a = &m[i].area, *w = &m[i].work;
        if (o->csv)
            printf("%d,\"%s\",\"%s\",%ld,%ld,%ld,%ld,%ld,%ld,%ld,%ld\n", i + 1, m[i].name,
                   m[i].primary ? "Yes" : "No", (long)a->left, (long)a->top,
                   (long)(a->right - a->left), (long)(a->bottom - a->top), (long)w->left,
                   (long)w->top, (long)(w->right - w->left), (long)(w->bottom - w->top));
        else
            printf("%d  %-14s %-8s %ld,%ld %ldx%ld  work %ld,%ld %ldx%ld\n", i + 1, m[i].name,
                   m[i].primary ? "primary" : "", (long)a->left, (long)a->top,
                   (long)(a->right - a->left), (long)(a->bottom - a->top), (long)w->left,
                   (long)w->top, (long)(w->right - w->left), (long)(w->bottom - w->top));
    }
    return 0;
}

/*
 * Writes the usage text.
 */
static void mn_usage(void)
{
    fprintf(stderr, "Usage: monitors [-c] [-f file]\n"
                    "       monitors -l [-c]\n"
                    "  -c  Write CSV.\n"
                    "  -l  Show the monitors that Windows uses now.\n"
                    "  -f  Read the EDID from a file, not from the registry.\n");
}

/*
 * Entry function of the "monitors" applet.
 */
int nb_applet_monitors(int argc, char **argv)
{
    struct mn_opts o;
    struct nb_getopt go;
    const char *file = NULL;
    BOOL list = FALSE;
    int c, rc = 0;

    memset(&o, 0, sizeof o);
    memset(&go, 0, sizeof go);
    while ((c = nb_getopt(argc, argv, "cf:l", &go)) != -1) {
        switch (c) {
        case 'c': o.csv = TRUE; break;
        case 'l': list = TRUE; break;
        case 'f': file = go.arg; break;
        default: mn_usage(); return 2;
        }
    }
    if (go.index < argc || (list && file != NULL)) {
        mn_usage();
        return 2;
    }
    if (list)
        return mn_list(&o);
    if (o.csv)
        printf("\"Name\",\"Monitor ID\",\"Serial number\",\"Manufactured\",\"EDID version\","
               "\"Image size\",\"Max. resolution\",\"Input\",\"Active\",\"Source\"\n");
    if (file != NULL) {
        rc = mn_file(&o, file);
    } else {
        mn_walk(&o, "SYSTEM\\CurrentControlSet\\Enum\\DISPLAY", "Device Parameters");
        mn_walk(&o, "Enum\\MONITOR", "");
        if (o.shown == 0 && !o.csv)
            printf("No monitor EDID was found in the registry.\n");
    }
    return rc;
}
