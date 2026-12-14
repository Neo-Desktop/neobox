/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * sound.cpp - The "sound" applet. Shows the lines of the sound mixers
 * with their volume and mute state, and sets the volume or the mute
 * state of a line.
 *
 * The functions are the same as those of SoundVolumeView (the mixer
 * part).
 *
 * Usage: sound [-c]
 *        sound [-d device] -l line [-v percent] [-m on|off]
 *   (none)  Show each line of each mixer device.
 *   -c      Write CSV.
 *   -d      Use this mixer device number. The default is 0.
 *   -l      The line to change: "N" is destination N (for example the
 *           speakers), and "N.M" is source M of destination N (for
 *           example the microphone).
 *   -v      Set the volume, from 0 to 100 percent.
 *   -m      Set the mute state: on or off.
 *
 * The applet uses the mixer functions of winmm.dll. On Windows Vista
 * and later, Windows maps these functions to the volume of the audio
 * endpoint.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>
#include <mmsystem.h>

#include "../applet.h"
#include "../lib/nbutil.h"

/* The volume and the mute controls of one line. */
struct snd_controls {
    BOOL has_volume, has_mute;
    MIXERCONTROLA volume, mute;
};

/*
 * Finds the control of the type type on the line line_id. Returns TRUE
 * if the line has such a control.
 */
static BOOL snd_find_control(HMIXEROBJ mx, DWORD line_id, DWORD type, MIXERCONTROLA *out)
{
    MIXERLINECONTROLSA mlc;

    memset(&mlc, 0, sizeof mlc);
    memset(out, 0, sizeof *out);
    mlc.cbStruct = sizeof mlc;
    mlc.dwLineID = line_id;
    mlc.dwControlType = type;
    mlc.cControls = 1;
    mlc.cbmxctrl = sizeof *out;
    mlc.pamxctrl = out;
    return mixerGetLineControlsA(mx, &mlc, MIXER_GETLINECONTROLSF_ONEBYTYPE) == MMSYSERR_NOERROR;
}

/*
 * Reads the volume and the mute controls of the line line_id.
 */
static void snd_get_controls(HMIXEROBJ mx, DWORD line_id, struct snd_controls *c)
{
    c->has_volume = snd_find_control(mx, line_id, MIXERCONTROL_CONTROLTYPE_VOLUME, &c->volume);
    c->has_mute = snd_find_control(mx, line_id, MIXERCONTROL_CONTROLTYPE_MUTE, &c->mute);
}

/*
 * Reads (set is FALSE) or writes (set is TRUE) the value of a control
 * for all channels of the line. channels is the channel count of the
 * line. For a read, value gets the value of the first channel.
 * Returns TRUE on success.
 */
static BOOL snd_value(HMIXEROBJ mx, const MIXERCONTROLA *ctl, DWORD channels, DWORD *value,
                      BOOL set)
{
    MIXERCONTROLDETAILS d;
    MIXERCONTROLDETAILS_UNSIGNED vals[8];
    DWORD i, n;

    if (ctl->fdwControl & MIXERCONTROL_CONTROLF_UNIFORM)
        n = 1;
    else
        n = channels == 0 ? 1 : (channels > 8 ? 8 : channels);
    memset(&d, 0, sizeof d);
    d.cbStruct = sizeof d;
    d.dwControlID = ctl->dwControlID;
    d.cChannels = n;
    d.cbDetails = sizeof vals[0];
    d.paDetails = vals;
    if (set) {
        for (i = 0; i < n; i++)
            vals[i].dwValue = *value;
        return mixerSetControlDetails(mx, &d, MIXER_SETCONTROLDETAILSF_VALUE) ==
               MMSYSERR_NOERROR;
    }
    if (mixerGetControlDetailsA(mx, &d, MIXER_GETCONTROLDETAILSF_VALUE) != MMSYSERR_NOERROR)
        return FALSE;
    *value = vals[0].dwValue;
    return TRUE;
}

/*
 * Converts a volume value of the control ctl into percent.
 */
static DWORD snd_percent(const MIXERCONTROLA *ctl, DWORD value)
{
    DWORD lo = ctl->Bounds.dwMinimum, hi = ctl->Bounds.dwMaximum;

    if (hi <= lo || value <= lo)
        return 0;
    if (value >= hi)
        return 100;
    return (DWORD)(((ULONGLONG)(value - lo) * 100 + (hi - lo) / 2) / (hi - lo));
}

/*
 * Shows one line. id is the line number text, for example "0" or "0.2".
 */
static void snd_show_line(HMIXEROBJ mx, UINT dev, const char *devname, const char *id,
                          const MIXERLINEA *line, BOOL csv)
{
    struct snd_controls c;
    char devtext[16], voltext[16], mutetext[8];
    DWORD v;

    snd_get_controls(mx, line->dwLineID, &c);
    sprintf(devtext, "%u", dev);
    voltext[0] = mutetext[0] = '\0';
    if (c.has_volume && snd_value(mx, &c.volume, line->cChannels, &v, FALSE))
        sprintf(voltext, "%lu%%", snd_percent(&c.volume, v));
    if (c.has_mute && snd_value(mx, &c.mute, line->cChannels, &v, FALSE))
        lstrcpyA(mutetext, v ? "yes" : "no");
    if (csv) {
        nb_csv_field(devtext, FALSE);
        nb_csv_field(devname, FALSE);
        nb_csv_field(id, FALSE);
        nb_csv_field(line->szName, FALSE);
        nb_csv_field(voltext, FALSE);
        nb_csv_field(mutetext, TRUE);
    } else {
        printf("  %-6s %-34s %7s %5s\n", id, line->szName, voltext, mutetext);
    }
}

/*
 * Shows all lines of all mixer devices. Returns the exit code.
 */
static int snd_list(BOOL csv)
{
    UINT devs = mixerGetNumDevs(), dev;

    if (devs == 0) {
        fprintf(stderr, "sound: this computer has no mixer device\n");
        return 1;
    }
    if (csv)
        printf("\"Device\",\"Device Name\",\"Line\",\"Name\",\"Volume\",\"Muted\"\n");
    for (dev = 0; dev < devs; dev++) {
        MIXERCAPSA caps;
        HMIXER h;
        DWORD d, s;

        if (mixerGetDevCapsA(dev, &caps, sizeof caps) != MMSYSERR_NOERROR)
            continue;
        if (mixerOpen(&h, dev, 0, 0, MIXER_OBJECTF_MIXER) != MMSYSERR_NOERROR)
            continue;
        if (!csv)
            printf("Device %u: %s\n  %-6s %-34s %7s %5s\n", dev, caps.szPname, "Line", "Name",
                   "Volume", "Muted");
        for (d = 0; d < caps.cDestinations; d++) {
            MIXERLINEA dl;
            char id[16];

            memset(&dl, 0, sizeof dl);
            dl.cbStruct = sizeof dl;
            dl.dwDestination = d;
            if (mixerGetLineInfoA((HMIXEROBJ)h, &dl, MIXER_GETLINEINFOF_DESTINATION) !=
                MMSYSERR_NOERROR)
                continue;
            sprintf(id, "%lu", d);
            snd_show_line((HMIXEROBJ)h, dev, caps.szPname, id, &dl, csv);
            for (s = 0; s < dl.cConnections; s++) {
                MIXERLINEA sl;

                memset(&sl, 0, sizeof sl);
                sl.cbStruct = sizeof sl;
                sl.dwDestination = d;
                sl.dwSource = s;
                if (mixerGetLineInfoA((HMIXEROBJ)h, &sl, MIXER_GETLINEINFOF_SOURCE) !=
                    MMSYSERR_NOERROR)
                    continue;
                sprintf(id, "%lu.%lu", d, s);
                snd_show_line((HMIXEROBJ)h, dev, caps.szPname, id, &sl, csv);
            }
        }
        if (!csv)
            printf("\n");
        mixerClose(h);
    }
    return 0;
}

/*
 * Converts the line text "N" or "N.M" into a destination and a source.
 * source gets (DWORD)-1 for a destination line. Returns TRUE if the
 * text is correct.
 */
static BOOL snd_parse_line(const char *text, DWORD *dest, DWORD *source)
{
    char buf[32];
    char *dot;
    unsigned long a, b;

    lstrcpynA(buf, text, sizeof buf);
    dot = strchr(buf, '.');
    if (dot != NULL)
        *dot++ = '\0';
    if (!nb_parse_ulong(buf, &a))
        return FALSE;
    *dest = a;
    *source = (DWORD)-1;
    if (dot != NULL) {
        if (!nb_parse_ulong(dot, &b))
            return FALSE;
        *source = b;
    }
    return TRUE;
}

/*
 * Sets the volume (if percent is not (DWORD)-1) and the mute state (if
 * mute is not -1) of one line. Returns the exit code.
 */
static int snd_set(UINT dev, const char *linetext, DWORD percent, int mute)
{
    HMIXER h;
    MIXERLINEA line;
    struct snd_controls c;
    DWORD dest, source, v;
    int rc = 0;

    if (!snd_parse_line(linetext, &dest, &source)) {
        fprintf(stderr, "sound: %s is not a line number\n", linetext);
        return 2;
    }
    if (mixerOpen(&h, dev, 0, 0, MIXER_OBJECTF_MIXER) != MMSYSERR_NOERROR) {
        fprintf(stderr, "sound: cannot open mixer device %u\n", dev);
        return 1;
    }
    memset(&line, 0, sizeof line);
    line.cbStruct = sizeof line;
    line.dwDestination = dest;
    line.dwSource = source == (DWORD)-1 ? 0 : source;
    if (mixerGetLineInfoA((HMIXEROBJ)h, &line,
                          source == (DWORD)-1 ? MIXER_GETLINEINFOF_DESTINATION
                                              : MIXER_GETLINEINFOF_SOURCE) != MMSYSERR_NOERROR) {
        fprintf(stderr, "sound: device %u has no line %s\n", dev, linetext);
        mixerClose(h);
        return 1;
    }
    snd_get_controls((HMIXEROBJ)h, line.dwLineID, &c);
    if (percent != (DWORD)-1) {
        if (!c.has_volume) {
            fprintf(stderr, "sound: line %s has no volume control\n", linetext);
            rc = 1;
        } else {
            DWORD lo = c.volume.Bounds.dwMinimum, hi = c.volume.Bounds.dwMaximum;
            v = lo + (DWORD)(((ULONGLONG)(hi - lo) * percent + 50) / 100);
            if (!snd_value((HMIXEROBJ)h, &c.volume, line.cChannels, &v, TRUE)) {
                fprintf(stderr, "sound: cannot set the volume of line %s\n", linetext);
                rc = 1;
            } else {
                printf("%s: volume %lu%%\n", line.szName, percent);
            }
        }
    }
    if (mute != -1) {
        if (!c.has_mute) {
            fprintf(stderr, "sound: line %s has no mute control\n", linetext);
            rc = 1;
        } else {
            v = (DWORD)mute;
            if (!snd_value((HMIXEROBJ)h, &c.mute, line.cChannels, &v, TRUE)) {
                fprintf(stderr, "sound: cannot set the mute state of line %s\n", linetext);
                rc = 1;
            } else {
                printf("%s: %s\n", line.szName, mute ? "muted" : "not muted");
            }
        }
    }
    mixerClose(h);
    return rc;
}

/*
 * Entry function of the "sound" applet.
 */
int nb_applet_sound(int argc, char **argv)
{
    struct nb_getopt go;
    const char *line = NULL;
    unsigned long dev = 0, n;
    DWORD percent = (DWORD)-1;
    BOOL csv = FALSE, bad = FALSE;
    int c, mute = -1;

    memset(&go, 0, sizeof go);
    while ((c = nb_getopt(argc, argv, "cd:l:v:m:", &go)) != -1) {
        if (c == 'c')
            csv = TRUE;
        else if (c == 'd' && nb_parse_ulong(go.arg, &n))
            dev = n;
        else if (c == 'l')
            line = go.arg;
        else if (c == 'v' && nb_parse_ulong(go.arg, &n) && n <= 100)
            percent = n;
        else if (c == 'm' && lstrcmpiA(go.arg, "on") == 0)
            mute = 1;
        else if (c == 'm' && lstrcmpiA(go.arg, "off") == 0)
            mute = 0;
        else
            bad = TRUE;
    }
    if (line == NULL && (percent != (DWORD)-1 || mute != -1))
        bad = TRUE;
    if (line != NULL && (csv || (percent == (DWORD)-1 && mute == -1)))
        bad = TRUE;
    if (bad || go.index < argc) {
        fprintf(stderr, "Usage: sound [-c]\n"
                        "       sound [-d device] -l line [-v percent] [-m on|off]\n"
                        "  -c  Write CSV.\n"
                        "  -d  Use this mixer device number (default 0).\n"
                        "  -l  The line: N (destination) or N.M (source M of N).\n"
                        "  -v  Set the volume, 0 to 100.\n"
                        "  -m  Set the mute state: on or off.\n");
        return 2;
    }
    if (line != NULL)
        return snd_set((UINT)dev, line, percent, mute);
    return snd_list(csv);
}
