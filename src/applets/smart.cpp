/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * smart.cpp - The "smart" applet. Shows the S.M.A.R.T. data of the ATA
 * and SATA disks: the model, the serial number, and each attribute with
 * its value, worst value, threshold and raw value.
 *
 * The functions are the same as those of DiskSmartView.
 *
 * Usage: smart [-d disk] [-c]
 *   -d  Show only this disk number (0 is the first disk).
 *   -c  Write CSV.
 *
 * On the NT family, the applet opens \\.\PhysicalDriveN. This needs an
 * administrator. On Windows 9x, it uses \\.\SMARTVSD (the SMARTVSD.VXD
 * driver). NVMe disks and disks behind most USB adapters do not give
 * S.M.A.R.T. data through these functions.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbutil.h"

#define SM_GET_VERSION 0x00074080UL   /* SMART_GET_VERSION */
#define SM_RCV_DRIVE_DATA 0x0007C088UL /* SMART_RCV_DRIVE_DATA */
#define SM_READ_ATTRIBUTES 0xD0
#define SM_READ_THRESHOLDS 0xD1
#define SM_CMD 0xB0
#define SM_IDENTIFY 0xEC
#define SM_MAX_DISKS 16

#pragma pack(push, 1)
/* The ATA registers of a command (IDEREGS). */
struct sm_regs {
    BYTE features, count, number, cyl_low, cyl_high, drive_head, command, reserved;
};

/* The input of SMART_RCV_DRIVE_DATA (SENDCMDINPARAMS). */
struct sm_in {
    DWORD buffer_size;
    struct sm_regs regs;
    BYTE drive;
    BYTE reserved[3];
    DWORD reserved2[4];
    BYTE buffer[1];
};

/* The output of SMART_RCV_DRIVE_DATA (SENDCMDOUTPARAMS), with a sector. */
struct sm_out {
    DWORD buffer_size;
    BYTE driver_error, ide_error, reserved[2];
    DWORD reserved2[2];
    BYTE buffer[512];
};

/* One attribute in the attribute sector. */
struct sm_attr {
    BYTE id;
    WORD flags;
    BYTE value, worst;
    BYTE raw[6];
    BYTE reserved;
};

/* One threshold in the threshold sector. */
struct sm_thresh {
    BYTE id;
    BYTE threshold;
    BYTE reserved[10];
};
#pragma pack(pop)

/* The names of the usual attributes. */
static const struct {
    BYTE id;
    const char *name;
} sm_names[] = {
    {1, "Raw Read Error Rate"},        {2, "Throughput Performance"},
    {3, "Spin-Up Time"},               {4, "Start/Stop Count"},
    {5, "Reallocated Sectors Count"},  {7, "Seek Error Rate"},
    {8, "Seek Time Performance"},      {9, "Power-On Hours"},
    {10, "Spin Retry Count"},          {11, "Calibration Retry Count"},
    {12, "Power Cycle Count"},         {170, "Available Reserved Space"},
    {171, "Program Fail Count"},       {172, "Erase Fail Count"},
    {173, "Wear Leveling Count"},      {174, "Unexpected Power Loss"},
    {177, "Wear Range Delta"},         {179, "Used Reserved Block Count"},
    {181, "Program Fail Count Total"}, {182, "Erase Fail Count Total"},
    {183, "Runtime Bad Block"},        {184, "End-to-End Error"},
    {187, "Reported Uncorrectable"},   {188, "Command Timeout"},
    {189, "High Fly Writes"},          {190, "Airflow Temperature"},
    {191, "G-Sense Error Rate"},       {192, "Power-off Retract Count"},
    {193, "Load Cycle Count"},         {194, "Temperature"},
    {195, "Hardware ECC Recovered"},   {196, "Reallocation Event Count"},
    {197, "Current Pending Sectors"},  {198, "Offline Uncorrectable"},
    {199, "UltraDMA CRC Error Count"}, {200, "Multi-Zone Error Rate"},
    {220, "Disk Shift"},               {222, "Loaded Hours"},
    {223, "Load Retry Count"},         {224, "Load Friction"},
    {225, "Load/Unload Cycle Count"},  {226, "Load-in Time"},
    {231, "SSD Life Left"},            {232, "Endurance Remaining"},
    {233, "Media Wearout Indicator"},  {240, "Head Flying Hours"},
    {241, "Total LBAs Written"},       {242, "Total LBAs Read"},
};

/*
 * Returns the name of an attribute, or "Unknown".
 */
static const char *sm_name(BYTE id)
{
    size_t i;

    for (i = 0; i < sizeof sm_names / sizeof sm_names[0]; i++) {
        if (sm_names[i].id == id)
            return sm_names[i].name;
    }
    return "Unknown";
}

/*
 * Sends one ATA command that reads a sector (SMART_RCV_DRIVE_DATA).
 * drive is the drive number (for the drive/head register and for
 * SMARTVSD). Returns FALSE on failure.
 */
static BOOL sm_read(HANDLE h, BYTE drive, BYTE command, BYTE features, struct sm_out *out)
{
    struct sm_in in;
    DWORD got;

    memset(&in, 0, sizeof in);
    memset(out, 0, sizeof *out);
    in.buffer_size = 512;
    in.regs.features = features;
    in.regs.count = 1;
    in.regs.number = 1;
    in.regs.drive_head = (BYTE)(0xA0 | ((drive & 1) << 4));
    in.regs.command = command;
    if (command == SM_CMD) {
        in.regs.cyl_low = 0x4F;
        in.regs.cyl_high = 0xC2;
    }
    in.drive = drive;
    return DeviceIoControl(h, SM_RCV_DRIVE_DATA, &in, sizeof in - 1, out, sizeof *out, &got,
                           NULL) &&
           got >= 16;
}

/*
 * Copies an ATA identify string (words with swapped bytes) into out,
 * without the spaces at the start and the end.
 */
static void sm_ata_string(const BYTE *id, int word, int words, char *out)
{
    int i, n = 0, start = 0;

    for (i = 0; i < words; i++) {
        out[n++] = (char)id[(word + i) * 2 + 1];
        out[n++] = (char)id[(word + i) * 2];
    }
    out[n] = '\0';
    while (n > 0 && (out[n - 1] == ' ' || out[n - 1] == '\0'))
        out[--n] = '\0';
    while (out[start] == ' ')
        start++;
    memmove(out, out + start, (size_t)(n - start + 1));
}

/*
 * Shows the data of one disk. Returns TRUE if the disk gave the data.
 */
static BOOL sm_disk(HANDLE h, int disk, BYTE drive, BOOL csv)
{
    struct sm_out ident, attrs, thresh;
    char model[48], serial[24], firmware[12], disk_text[8];
    int i;

    if (!sm_read(h, drive, SM_CMD, SM_READ_ATTRIBUTES, &attrs))
        return FALSE;
    if (!sm_read(h, drive, SM_CMD, SM_READ_THRESHOLDS, &thresh))
        memset(&thresh, 0, sizeof thresh);
    if (sm_read(h, drive, SM_IDENTIFY, 0, &ident)) {
        sm_ata_string(ident.buffer, 27, 20, model);
        sm_ata_string(ident.buffer, 10, 10, serial);
        sm_ata_string(ident.buffer, 23, 4, firmware);
    } else {
        lstrcpyA(model, "?");
        serial[0] = '\0';
        firmware[0] = '\0';
    }
    sprintf(disk_text, "%d", disk);
    if (!csv)
        printf("Disk %d: %s, serial %s, firmware %s\n\n  %3s %-28s %5s %5s %6s %16s  %s\n",
               disk, model, serial, firmware, "ID", "Attribute", "Value", "Worst", "Thresh",
               "Raw", "Status");
    for (i = 0; i < 30; i++) {
        const struct sm_attr *a = (const struct sm_attr *)(attrs.buffer + 2) + i;
        ULONGLONG raw = 0;
        BYTE limit = 0;
        char id[8], val[8], worst[8], lim[8], rawtext[32];
        const char *status;
        int k;

        if (a->id == 0)
            continue;
        for (k = 5; k >= 0; k--)
            raw = (raw << 8) | a->raw[k];
        /* The threshold table can have another order; find the ID. */
        for (k = 0; k < 30; k++) {
            const struct sm_thresh *tk = (const struct sm_thresh *)(thresh.buffer + 2) + k;
            if (tk->id == a->id) {
                limit = tk->threshold;
                break;
            }
        }
        status = limit != 0 && a->value <= limit ? "FAILING" : "OK";
        sprintf(id, "%u", a->id);
        sprintf(val, "%u", a->value);
        sprintf(worst, "%u", a->worst);
        sprintf(lim, "%u", limit);
        nb_format_u64(raw, rawtext, FALSE);
        if (csv) {
            nb_csv_field(disk_text, FALSE);
            nb_csv_field(model, FALSE);
            nb_csv_field(serial, FALSE);
            nb_csv_field(id, FALSE);
            nb_csv_field(sm_name(a->id), FALSE);
            nb_csv_field(val, FALSE);
            nb_csv_field(worst, FALSE);
            nb_csv_field(lim, FALSE);
            nb_csv_field(rawtext, FALSE);
            nb_csv_field(status, TRUE);
        } else {
            printf("  %3s %-28s %5s %5s %6s %16s  %s\n", id, sm_name(a->id), val, worst, lim,
                   rawtext, status);
        }
    }
    if (!csv)
        printf("\n");
    return TRUE;
}

/*
 * Entry function of the "smart" applet.
 */
int nb_applet_smart(int argc, char **argv)
{
    struct nb_getopt go;
    unsigned long only = (unsigned long)-1, n;
    BOOL csv = FALSE, bad = FALSE;
    int c, disk, shown = 0, opened = 0;

    memset(&go, 0, sizeof go);
    while ((c = nb_getopt(argc, argv, "d:c", &go)) != -1) {
        if (c == 'c')
            csv = TRUE;
        else if (c == 'd' && nb_parse_ulong(go.arg, &n) && n < SM_MAX_DISKS)
            only = n;
        else
            bad = TRUE;
    }
    if (bad || go.index < argc) {
        fprintf(stderr, "Usage: smart [-d disk] [-c]\n"
                        "  -d  Show only this disk number.\n"
                        "  -c  Write CSV.\n");
        return 2;
    }
    if (csv)
        printf("\"Disk\",\"Model\",\"Serial\",\"ID\",\"Attribute\",\"Value\",\"Worst\","
               "\"Threshold\",\"Raw\",\"Status\"\n");

    for (disk = 0; disk < SM_MAX_DISKS; disk++) {
        char path[32];
        HANDLE h;

        if (only != (unsigned long)-1 && (unsigned long)disk != only)
            continue;
        if (nb_is_win9x()) {
            /* SMARTVSD knows the four IDE positions, 0 to 3. */
            if (disk > 3)
                break;
            lstrcpyA(path, "\\\\.\\SMARTVSD");
        } else {
            sprintf(path, "\\\\.\\PhysicalDrive%d", disk);
        }
        h = CreateFileA(path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                        NULL, OPEN_EXISTING, 0, NULL);
        if (h == INVALID_HANDLE_VALUE) {
            if (GetLastError() == ERROR_ACCESS_DENIED) {
                fprintf(stderr, "smart: %s: access denied (run as administrator)\n", path);
                opened++;
            }
            continue;
        }
        opened++;
        if (sm_disk(h, disk, (BYTE)disk, csv))
            shown++;
        else if (!csv)
            printf("Disk %d: no S.M.A.R.T. data (not an ATA disk, or S.M.A.R.T. is off)\n\n",
                   disk);
        CloseHandle(h);
    }
    if (opened == 0)
        fprintf(stderr, "smart: no disk found\n");
    return shown > 0 ? 0 : 1;
}
