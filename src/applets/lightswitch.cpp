/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * lightswitch.cpp - The "lightswitch" applet. Changes between the dark
 * and the light theme, now or on a schedule, as Light Switch of
 * PowerToys does.
 *
 * Usage: lightswitch [status]
 *        lightswitch dark | light | toggle [-m apps|system|both]
 *        lightswitch -s HH:MM -e HH:MM [-m ...]   Light from -s, dark from -e.
 *        lightswitch -l LAT,LON [-m ...]          Light from sunrise to sunset.
 *        lightswitch -l LAT,LON -q                Show the sunrise and sunset.
 *   -m  Windows 10 and later: change the theme of the apps, of Windows
 *       (the taskbar and the Start menu), or both (the default).
 *
 * On Windows 10 and later, the applet sets the AppsUseLightTheme and
 * SystemUsesLightTheme values. Older versions have no dark theme; there
 * the applet turns High Contrast on for "dark" and off for "light".
 * With a schedule, the applet runs until CTRL+C.
 */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbutil.h"

#define LS_KEY "Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize"
#define LS_PI 3.14159265358979323846

/* Which themes the applet changes. */
static int ls_targets = 3; /* 1 apps, 2 system, 3 both. */

/* The stop event that CTRL+C sets. */
static HANDLE ls_stop;

/*
 * Returns TRUE if Windows has the light and dark theme values (Windows
 * 10 and later).
 */
static BOOL ls_has_themes(void)
{
    DWORD v;

    return nb_nt_at_least(10, 0) &&
           nb_reg_dword(HKEY_CURRENT_USER, LS_KEY, "AppsUseLightTheme", &v, 0);
}

/*
 * Returns TRUE if the current theme is dark (or High Contrast is on,
 * on older versions).
 */
static BOOL ls_is_dark(void)
{
    if (ls_has_themes()) {
        DWORD v = 1;
        nb_reg_dword(HKEY_CURRENT_USER, LS_KEY,
                     ls_targets == 2 ? "SystemUsesLightTheme" : "AppsUseLightTheme", &v, 0);
        return v == 0;
    } else {
        HIGHCONTRASTA hc;
        memset(&hc, 0, sizeof hc);
        hc.cbSize = sizeof hc;
        return SystemParametersInfoA(SPI_GETHIGHCONTRAST, sizeof hc, &hc, 0) &&
               (hc.dwFlags & HCF_HIGHCONTRASTON);
    }
}

/*
 * Sets the dark (dark TRUE) or the light theme. Returns NO_ERROR or a
 * Windows error code.
 */
static DWORD ls_set(BOOL dark)
{
    DWORD light = dark ? 0 : 1;

    if (ls_has_themes()) {
        HKEY key;
        LONG r = RegOpenKeyExA(HKEY_CURRENT_USER, LS_KEY, 0, KEY_SET_VALUE, &key);
        DWORD_PTR res;
        if (r != ERROR_SUCCESS)
            return (DWORD)r;
        if (ls_targets & 1)
            r = RegSetValueExA(key, "AppsUseLightTheme", 0, REG_DWORD, (const BYTE *)&light,
                               sizeof light);
        if (r == ERROR_SUCCESS && (ls_targets & 2))
            r = RegSetValueExA(key, "SystemUsesLightTheme", 0, REG_DWORD, (const BYTE *)&light,
                               sizeof light);
        RegCloseKey(key);
        SendMessageTimeoutA(HWND_BROADCAST, WM_SETTINGCHANGE, 0, (LPARAM) "ImmersiveColorSet",
                            SMTO_ABORTIFHUNG, 5000, &res);
        return (DWORD)r;
    } else {
        HIGHCONTRASTA hc;
        memset(&hc, 0, sizeof hc);
        hc.cbSize = sizeof hc;
        if (!SystemParametersInfoA(SPI_GETHIGHCONTRAST, sizeof hc, &hc, 0))
            return GetLastError() != NO_ERROR ? GetLastError() : ERROR_NOT_SUPPORTED;
        if (dark)
            hc.dwFlags |= HCF_HIGHCONTRASTON;
        else
            hc.dwFlags &= ~HCF_HIGHCONTRASTON;
        if (!SystemParametersInfoA(SPI_SETHIGHCONTRAST, sizeof hc, &hc,
                                   SPIF_SENDCHANGE | SPIF_UPDATEINIFILE))
            return GetLastError() != NO_ERROR ? GetLastError() : ERROR_NOT_SUPPORTED;
        return NO_ERROR;
    }
}

/*
 * Calculates the local sunrise and sunset of today, in minutes after
 * midnight, with the NOAA approximation. Returns FALSE on days with no
 * sunrise or no sunset (polar day or night).
 */
static BOOL ls_sun(double lat, double lon, int *rise, int *set)
{
    SYSTEMTIME st;
    TIME_ZONE_INFORMATION tz;
    DWORD zone;
    double day, gamma, eqtime, decl, ha, cosha, offset;
    static const int mdays[] = {0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334};

    GetLocalTime(&st);
    day = mdays[st.wMonth - 1] + st.wDay;
    if (st.wMonth > 2 && st.wYear % 4 == 0 && (st.wYear % 100 != 0 || st.wYear % 400 == 0))
        day++;
    gamma = 2 * LS_PI / 365 * (day - 1);
    eqtime = 229.18 * (0.000075 + 0.001868 * cos(gamma) - 0.032077 * sin(gamma) -
                       0.014615 * cos(2 * gamma) - 0.040849 * sin(2 * gamma));
    decl = 0.006918 - 0.399912 * cos(gamma) + 0.070257 * sin(gamma) -
           0.006758 * cos(2 * gamma) + 0.000907 * sin(2 * gamma) -
           0.002697 * cos(3 * gamma) + 0.00148 * sin(3 * gamma);
    cosha = cos(90.833 * LS_PI / 180) / (cos(lat * LS_PI / 180) * cos(decl)) -
            tan(lat * LS_PI / 180) * tan(decl);
    if (cosha < -1 || cosha > 1)
        return FALSE;
    ha = acos(cosha) * 180 / LS_PI;
    zone = GetTimeZoneInformation(&tz);
    /* The offset of local time from UTC, in minutes. */
    offset = -(double)tz.Bias - (zone == TIME_ZONE_ID_DAYLIGHT ? (double)tz.DaylightBias : 0);
    *rise = (int)(720 - 4 * (lon + ha) - eqtime + offset + 0.5);
    *set = (int)(720 - 4 * (lon - ha) - eqtime + offset + 0.5);
    *rise = ((*rise % 1440) + 1440) % 1440;
    *set = ((*set % 1440) + 1440) % 1440;
    return TRUE;
}

/*
 * Reads "HH:MM" as minutes after midnight. Returns FALSE if the text
 * is not a time.
 */
static BOOL ls_time(const char *text, int *minutes)
{
    unsigned h, m;
    char extra;

    if (sscanf(text, "%u:%u%c", &h, &m, &extra) != 2 || h > 23 || m > 59)
        return FALSE;
    *minutes = (int)(h * 60 + m);
    return TRUE;
}

/*
 * Returns TRUE if the minute now is in the light period from light to
 * dark (the period can go past midnight).
 */
static BOOL ls_in_light(int now, int light, int dark)
{
    if (light <= dark)
        return now >= light && now < dark;
    return now >= light || now < dark;
}

/*
 * Console control handler: sets the stop event.
 */
static BOOL WINAPI ls_ctrl(DWORD type)
{
    (void)type;
    SetEvent(ls_stop);
    return TRUE;
}

/*
 * Runs the schedule until CTRL+C. With a location, calculates the sun
 * times again each day. Returns the exit code.
 */
static int ls_schedule(int light, int dark, BOOL sun, double lat, double lon)
{
    int last = -1;
    WORD day = 0;

    ls_stop = CreateEventA(NULL, TRUE, FALSE, NULL);
    SetConsoleCtrlHandler(ls_ctrl, TRUE);
    printf("Light from %02d:%02d, dark from %02d:%02d. Press CTRL+C to stop.\n", light / 60,
           light % 60, dark / 60, dark % 60);
    fflush(stdout);
    for (;;) {
        SYSTEMTIME st;
        int want;
        GetLocalTime(&st);
        if (sun && st.wDay != day) {
            day = st.wDay;
            if (!ls_sun(lat, lon, &light, &dark)) {
                /* Polar day or night: keep the last state. */
                light = dark = 0;
            }
        }
        want = ls_in_light(st.wHour * 60 + st.wMinute, light, dark) ? 0 : 1;
        if (light != dark && want != last) {
            DWORD err = ls_set(want == 1);
            if (err != NO_ERROR)
                nb_win_error("lightswitch", "cannot change the theme", err);
            else
                printf("%02u:%02u %s theme\n", st.wHour, st.wMinute, want ? "Dark" : "Light");
            fflush(stdout);
            last = want;
        }
        if (WaitForSingleObject(ls_stop, 30000) == WAIT_OBJECT_0)
            break;
    }
    SetConsoleCtrlHandler(ls_ctrl, FALSE);
    CloseHandle(ls_stop);
    return 0;
}

/*
 * Writes the usage text to standard error.
 */
static void ls_usage(void)
{
    fprintf(stderr, "Usage: lightswitch [status | dark | light | toggle] [-m apps|system|both]\n"
                    "       lightswitch -s HH:MM -e HH:MM [-m ...]\n"
                    "       lightswitch -l LAT,LON [-q] [-m ...]\n");
}

/*
 * Entry function of the "lightswitch" applet.
 */
int nb_applet_lightswitch(int argc, char **argv)
{
    struct nb_getopt go;
    const char *cmd = "status";
    double lat = 0, lon = 0;
    int c, light = -1, dark = -1;
    BOOL sun = FALSE, query = FALSE, bad = FALSE;
    DWORD err;

    memset(&go, 0, sizeof go);
    while ((c = nb_getopt(argc, argv, "m:s:e:l:q", &go)) != -1) {
        switch (c) {
        case 'm':
            if (lstrcmpiA(go.arg, "apps") == 0)
                ls_targets = 1;
            else if (lstrcmpiA(go.arg, "system") == 0)
                ls_targets = 2;
            else if (lstrcmpiA(go.arg, "both") == 0)
                ls_targets = 3;
            else
                bad = TRUE;
            break;
        case 's': bad |= !ls_time(go.arg, &light); break;
        case 'e': bad |= !ls_time(go.arg, &dark); break;
        case 'l': {
            char extra;
            sun = sscanf(go.arg, "%lf,%lf%c", &lat, &lon, &extra) == 2 && lat >= -90 &&
                  lat <= 90 && lon >= -180 && lon <= 180;
            bad |= !sun;
            break;
        }
        case 'q': query = TRUE; break;
        default: bad = TRUE; break;
        }
    }
    if (go.index < argc)
        cmd = argv[go.index++];
    if (bad || go.index < argc || (light >= 0) != (dark >= 0) || (sun && light >= 0) ||
        (query && !sun) ||
        ((sun || light >= 0) && argc > 1 && lstrcmpiA(cmd, "status") != 0)) {
        ls_usage();
        return 2;
    }
    if (sun) {
        if (!ls_sun(lat, lon, &light, &dark)) {
            fprintf(stderr, "lightswitch: the sun does not rise or set there today\n");
            return 1;
        }
        if (query) {
            printf("Sunrise %02d:%02d, sunset %02d:%02d\n", light / 60, light % 60, dark / 60,
                   dark % 60);
            return 0;
        }
    }
    if (light >= 0)
        return ls_schedule(light, dark, sun, lat, lon);
    if (lstrcmpiA(cmd, "status") == 0) {
        printf("%s theme%s\n", ls_is_dark() ? "Dark" : "Light",
               ls_has_themes() ? "" : " (High Contrast is the dark theme on this Windows)");
        return 0;
    }
    if (lstrcmpiA(cmd, "dark") != 0 && lstrcmpiA(cmd, "light") != 0 &&
        lstrcmpiA(cmd, "toggle") != 0) {
        ls_usage();
        return 2;
    }
    {
        BOOL dark_now = lstrcmpiA(cmd, "toggle") == 0 ? !ls_is_dark()
                                                      : lstrcmpiA(cmd, "dark") == 0;
        err = ls_set(dark_now);
        if (err != NO_ERROR) {
            nb_win_error("lightswitch", "cannot change the theme", err);
            return 1;
        }
        printf("%s theme\n", dark_now ? "Dark" : "Light");
    }
    return 0;
}
