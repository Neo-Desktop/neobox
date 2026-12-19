/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * lsusb.cpp - The "lsusb" applet. Shows the USB devices, as lsusb does
 * on Linux.
 *
 * Usage: lsusb [-a] [-c] [-d vid:[pid]]
 *   -a          Also show the interfaces of composite devices (MI_nn).
 *   -c          Write CSV.
 *   -d vid:pid  Show only the devices with this vendor ID (and product ID).
 *
 * Each line has the form "Bus 001 Device 004: ID 046d:c52b Name". The
 * bus number is the number that Windows gives the USB host controller,
 * and the device number is the port address. Windows has no list of
 * vendor names, so the applet shows the manufacturer that the driver
 * gives. The applet uses SetupAPI (Windows 98, 2000 and later).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbsetup.h"
#include "../lib/nbutil.h"

/* The settings and the count of devices. */
struct lu_ctx {
    BOOL all, csv;
    long vid, pid; /* -1 for "all". */
    unsigned long shown;
};

/*
 * Writes the usage text to standard error.
 */
static void lu_usage(void)
{
    fprintf(stderr, "Usage: lsusb [-a] [-c] [-d vid:[pid]]\n"
                    "  -a  Also show the interfaces of composite devices.\n"
                    "  -c  Write CSV.\n"
                    "  -d  Show only the devices with this vendor ID (and product ID).\n");
}

/*
 * Reads "vid:pid" or "vid:" into the context. Returns FALSE if the text
 * is not correct.
 */
static BOOL lu_filter(const char *text, struct lu_ctx *c)
{
    char *end;

    c->vid = strtol(text, &end, 16);
    if (end == text || *end != ':')
        return FALSE;
    text = end + 1;
    if (*text == '\0')
        return TRUE;
    c->pid = strtol(text, &end, 16);
    return end != text && *end == '\0';
}

/*
 * Writes one USB device. Called by nb_setup_enum.
 */
static BOOL lu_device(const struct nb_setup_dev *d, void *ctx)
{
    struct lu_ctx *c = (struct lu_ctx *)ctx;
    const char *ids = d->hwid[0] != '\0' ? d->hwid : d->inst;
    long vid = nb_setup_hex(ids, "VID_"), pid = nb_setup_hex(ids, "PID_");
    long iface = nb_setup_hex(d->inst, "&MI_");
    char id[16], bus[8], dev[8];

    if (iface >= 0 && !c->all)
        return TRUE;
    if (c->vid >= 0 && vid != c->vid)
        return TRUE;
    if (c->pid >= 0 && pid != c->pid)
        return TRUE;
    if (vid >= 0 && pid >= 0)
        sprintf(id, "%04lx:%04lx", (unsigned long)vid, (unsigned long)pid);
    else
        lstrcpyA(id, "0000:0000");
    sprintf(bus, "%03lu", d->bus == 0xFFFFFFFF ? 0UL : (unsigned long)d->bus);
    sprintf(dev, "%03lu", d->address == 0xFFFFFFFF ? 0UL : (unsigned long)d->address);
    c->shown++;
    if (c->csv) {
        nb_csv_field(bus, FALSE);
        nb_csv_field(dev, FALSE);
        nb_csv_field(id, FALSE);
        nb_csv_field(d->name, FALSE);
        nb_csv_field(d->mfg, FALSE);
        nb_csv_field(d->cls, FALSE);
        nb_csv_field(d->inst, TRUE);
        return TRUE;
    }
    printf("Bus %s Device %s: ID %s %s%s%s\n", bus, dev, id, d->mfg, d->mfg[0] ? " " : "",
           d->name);
    return TRUE;
}

/*
 * Entry function of the "lsusb" applet.
 */
int nb_applet_lsusb(int argc, char **argv)
{
    struct lu_ctx c;
    struct nb_getopt st;
    DWORD err;
    int ch;

    memset(&c, 0, sizeof c);
    memset(&st, 0, sizeof st);
    c.vid = c.pid = -1;
    while ((ch = nb_getopt(argc, argv, "acd:", &st)) != -1) {
        switch (ch) {
        case 'a': c.all = TRUE; break;
        case 'c': c.csv = TRUE; break;
        case 'd':
            if (!lu_filter(st.arg, &c)) {
                fprintf(stderr, "lsusb: bad device ID '%s' (use vid:pid)\n", st.arg);
                return 2;
            }
            break;
        default:
            lu_usage();
            return 2;
        }
    }
    if (st.index < argc) {
        lu_usage();
        return 2;
    }
    if (c.csv)
        printf("\"Bus\",\"Device\",\"ID\",\"Name\",\"Manufacturer\",\"Class\",\"Instance ID\"\n");
    err = nb_setup_enum("USB", lu_device, &c);
    if (err == ERROR_CALL_NOT_IMPLEMENTED) {
        fprintf(stderr, "lsusb: this Windows has no SetupAPI (Windows 98, 2000 or later)\n");
        return 1;
    }
    if (err != ERROR_SUCCESS && err != ERROR_INVALID_DATA) {
        nb_win_error("lsusb", "cannot read the USB devices", err);
        return 1;
    }
    return 0;
}
