/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * lspci.cpp - The "lspci" applet. Shows the PCI devices, as lspci does
 * on Linux.
 *
 * Usage: lspci [-n] [-v] [-c] [-d ven:[dev]]
 *   -n          Show the numbers of the class, vendor and device only.
 *   -v          Also show the manufacturer, the subsystem and the
 *               revision under each device.
 *   -c          Write CSV.
 *   -d ven:dev  Show only the devices with this vendor ID (and device ID).
 *
 * Each line has the form "00:02.0 VGA compatible controller [0300]:
 * Name [8086:9a49]", sorted by bus, device and function. Windows has no
 * list of vendor names, so the applet shows the name that the driver
 * gives. The applet uses SetupAPI (Windows 98, 2000 and later).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbsetup.h"
#include "../lib/nbutil.h"

#define LP_MAX 512

/* One PCI device. */
struct lp_dev {
    unsigned bus, dev, fn;
    long ven, id, cls, subsys, rev;
    char name[256], mfg[128];
};

/* The devices and the settings. */
struct lp_ctx {
    struct lp_dev *devs;
    int count;
    long ven, id; /* -d filter, or -1. */
};

/* A class name for a base class and subclass (0xFF: all subclasses). */
struct lp_class {
    unsigned char base, sub;
    const char *name;
};

/* The PCI class names, from the PCI Code and ID Assignment Specification. */
static const struct lp_class lp_classes[] = {
    {0x00, 0x01, "VGA compatible unclassified device"},
    {0x01, 0x00, "SCSI storage controller"},
    {0x01, 0x01, "IDE interface"},
    {0x01, 0x04, "RAID bus controller"},
    {0x01, 0x06, "SATA controller"},
    {0x01, 0x07, "Serial Attached SCSI controller"},
    {0x01, 0x08, "Non-Volatile memory controller"},
    {0x01, 0xFF, "Mass storage controller"},
    {0x02, 0x00, "Ethernet controller"},
    {0x02, 0x80, "Network controller"},
    {0x02, 0xFF, "Network controller"},
    {0x03, 0x00, "VGA compatible controller"},
    {0x03, 0x02, "3D controller"},
    {0x03, 0xFF, "Display controller"},
    {0x04, 0x01, "Multimedia audio controller"},
    {0x04, 0x03, "Audio device"},
    {0x04, 0xFF, "Multimedia controller"},
    {0x05, 0xFF, "Memory controller"},
    {0x06, 0x00, "Host bridge"},
    {0x06, 0x01, "ISA bridge"},
    {0x06, 0x04, "PCI bridge"},
    {0x06, 0x07, "CardBus bridge"},
    {0x06, 0xFF, "Bridge"},
    {0x07, 0x00, "Serial controller"},
    {0x07, 0x80, "Communication controller"},
    {0x07, 0xFF, "Communication controller"},
    {0x08, 0x05, "SD Host controller"},
    {0x08, 0xFF, "System peripheral"},
    {0x09, 0xFF, "Input device controller"},
    {0x0B, 0xFF, "Processor"},
    {0x0C, 0x03, "USB controller"},
    {0x0C, 0x05, "SMBus"},
    {0x0C, 0x00, "FireWire (IEEE 1394)"},
    {0x0C, 0xFF, "Serial bus controller"},
    {0x0D, 0xFF, "Wireless controller"},
    {0x10, 0xFF, "Encryption controller"},
    {0x11, 0xFF, "Signal processing controller"},
    {0x12, 0xFF, "Processing accelerators"},
};

/*
 * Writes the usage text to standard error.
 */
static void lp_usage(void)
{
    fprintf(stderr, "Usage: lspci [-n] [-v] [-c] [-d ven:[dev]]\n"
                    "  -n  Show numbers only.\n"
                    "  -v  Also show the manufacturer, the subsystem and the revision.\n"
                    "  -c  Write CSV.\n"
                    "  -d  Show only the devices with this vendor ID (and device ID).\n");
}

/*
 * Returns the name of a class code (base class in bits 8-15, subclass
 * in bits 0-7). Returns "Unclassified device" if the table has no name.
 */
static const char *lp_class_name(long cls)
{
    unsigned base = (unsigned)(cls >> 8) & 0xFF, sub = (unsigned)cls & 0xFF;
    size_t i;

    if (cls < 0)
        return "Unclassified device";
    for (i = 0; i < sizeof lp_classes / sizeof lp_classes[0]; i++)
        if (lp_classes[i].base == base && (lp_classes[i].sub == sub || lp_classes[i].sub == 0xFF))
            return lp_classes[i].name;
    return "Unclassified device";
}

/*
 * Keeps one PCI device. Called by nb_setup_enum.
 */
static BOOL lp_device(const struct nb_setup_dev *d, void *ctx)
{
    struct lp_ctx *c = (struct lp_ctx *)ctx;
    const char *ids = d->hwid[0] != '\0' ? d->hwid : d->inst;
    struct lp_dev *p;
    long cc;

    if (c->count >= LP_MAX)
        return FALSE;
    p = &c->devs[c->count];
    memset(p, 0, sizeof *p);
    p->ven = nb_setup_hex(ids, "VEN_");
    p->id = nb_setup_hex(ids, "DEV_");
    p->subsys = nb_setup_hex(ids, "SUBSYS_");
    p->rev = nb_setup_hex(ids, "REV_");
    if (c->ven >= 0 && p->ven != c->ven)
        return TRUE;
    if (c->id >= 0 && p->id != c->id)
        return TRUE;
    /* "CC_0300" or "CC_030000": keep the base class and subclass. */
    cc = nb_setup_hex(d->compat, "CC_");
    if (cc < 0)
        cc = nb_setup_hex(ids, "CC_");
    p->cls = cc > 0xFFFF ? cc >> 8 : cc;
    if (d->bus != 0xFFFFFFFF)
        p->bus = (unsigned)d->bus;
    if (d->address != 0xFFFFFFFF) {
        p->dev = (unsigned)(d->address >> 16) & 0x1F;
        p->fn = (unsigned)d->address & 0x07;
    }
    lstrcpynA(p->name, d->name, sizeof p->name);
    lstrcpynA(p->mfg, d->mfg, sizeof p->mfg);
    c->count++;
    return TRUE;
}

/*
 * Compares two devices by bus, device and function, for qsort.
 */
static int lp_compare(const void *a, const void *b)
{
    const struct lp_dev *x = (const struct lp_dev *)a, *y = (const struct lp_dev *)b;
    unsigned kx = (x->bus << 8) | (x->dev << 3) | x->fn;
    unsigned ky = (y->bus << 8) | (y->dev << 3) | y->fn;
    return kx < ky ? -1 : kx > ky;
}

/*
 * Writes one device as text (numbers only if numeric is TRUE).
 */
static void lp_print(const struct lp_dev *p, BOOL numeric, BOOL verbose)
{
    unsigned long ven = (unsigned long)(p->ven & 0xFFFF), id = (unsigned long)(p->id & 0xFFFF);

    printf("%02x:%02x.%u ", p->bus, p->dev, p->fn);
    if (numeric)
        printf("%04lx: %04lx:%04lx", (unsigned long)(p->cls & 0xFFFF), ven, id);
    else
        printf("%s [%04lx]: %s [%04lx:%04lx]", lp_class_name(p->cls),
               (unsigned long)(p->cls & 0xFFFF), p->name, ven, id);
    if (p->rev >= 0)
        printf(" (rev %02lx)", (unsigned long)p->rev);
    putchar('\n');
    if (!verbose)
        return;
    if (p->mfg[0] != '\0')
        printf("\tManufacturer: %s\n", p->mfg);
    if (p->subsys >= 0)
        printf("\tSubsystem: %04lx:%04lx\n", (unsigned long)p->subsys & 0xFFFF,
               ((unsigned long)p->subsys >> 16) & 0xFFFF);
    putchar('\n');
}

/*
 * Writes one device as a CSV row.
 */
static void lp_csv(const struct lp_dev *p)
{
    char slot[16], cls[8], id[16];

    sprintf(slot, "%02x:%02x.%u", p->bus, p->dev, p->fn);
    sprintf(cls, "%04lx", (unsigned long)(p->cls & 0xFFFF));
    sprintf(id, "%04lx:%04lx", (unsigned long)(p->ven & 0xFFFF), (unsigned long)(p->id & 0xFFFF));
    nb_csv_field(slot, FALSE);
    nb_csv_field(cls, FALSE);
    nb_csv_field(lp_class_name(p->cls), FALSE);
    nb_csv_field(id, FALSE);
    nb_csv_field(p->name, FALSE);
    nb_csv_field(p->mfg, TRUE);
}

/*
 * Entry function of the "lspci" applet.
 */
int nb_applet_lspci(int argc, char **argv)
{
    struct lp_ctx c;
    struct nb_getopt st;
    BOOL numeric = FALSE, verbose = FALSE, csv = FALSE;
    DWORD err;
    int ch, i;

    memset(&c, 0, sizeof c);
    memset(&st, 0, sizeof st);
    c.ven = c.id = -1;
    while ((ch = nb_getopt(argc, argv, "nvcd:", &st)) != -1) {
        char *end;
        switch (ch) {
        case 'n': numeric = TRUE; break;
        case 'v': verbose = TRUE; break;
        case 'c': csv = TRUE; break;
        case 'd':
            c.ven = strtol(st.arg, &end, 16);
            if (end == st.arg || *end != ':') {
                fprintf(stderr, "lspci: bad device ID '%s' (use ven:dev)\n", st.arg);
                return 2;
            }
            if (end[1] != '\0')
                c.id = strtol(end + 1, NULL, 16);
            break;
        default:
            lp_usage();
            return 2;
        }
    }
    if (st.index < argc) {
        lp_usage();
        return 2;
    }
    c.devs = (struct lp_dev *)malloc(sizeof *c.devs * LP_MAX);
    if (c.devs == NULL) {
        fprintf(stderr, "lspci: out of memory\n");
        return 1;
    }
    err = nb_setup_enum("PCI", lp_device, &c);
    if (err == ERROR_CALL_NOT_IMPLEMENTED) {
        fprintf(stderr, "lspci: this Windows has no SetupAPI (Windows 98, 2000 or later)\n");
        free(c.devs);
        return 1;
    }
    if (err != ERROR_SUCCESS && err != ERROR_INVALID_DATA) {
        nb_win_error("lspci", "cannot read the PCI devices", err);
        free(c.devs);
        return 1;
    }
    qsort(c.devs, (size_t)c.count, sizeof *c.devs, lp_compare);
    if (csv)
        printf("\"Slot\",\"Class\",\"Class Name\",\"ID\",\"Name\",\"Manufacturer\"\n");
    for (i = 0; i < c.count; i++) {
        if (csv)
            lp_csv(&c.devs[i]);
        else
            lp_print(&c.devs[i], numeric, verbose);
    }
    free(c.devs);
    return 0;
}
