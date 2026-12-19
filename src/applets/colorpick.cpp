/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * colorpick.cpp - The "colorpick" applet. Shows the color of a screen
 * pixel in many formats and copies one format to the clipboard, as the
 * Color Picker of PowerToys does.
 *
 * Usage: colorpick [-f format] [-n]          Pick with the mouse.
 *        colorpick -x X -y Y [-f format] [-n] Read one pixel.
 *        colorpick -r RRGGBB [-f format] [-n] Convert a color.
 *   -f  The format to copy: hex (the default), rgb, hsl, hsv, cmyk or
 *       dec.
 *   -n  Do not copy to the clipboard.
 *
 * To pick, move the mouse. The line shows the color under the mouse.
 * Push the left button or ENTER to pick. ESC stops without a pick.
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbscreen.h"
#include "../lib/nbutil.h"

/* The color formats that the applet writes. */
static const char *const cp_formats[] = {"hex", "rgb", "hsl", "hsv", "cmyk", "dec"};

/*
 * Converts red, green and blue (0 to 255) to hue (0 to 360),
 * saturation and lightness or value (0 to 100). hsv selects HSV,
 * else HSL.
 */
static void cp_hue(int r, int g, int b, BOOL hsv, int *h, int *s, int *l)
{
    double rf = r / 255.0, gf = g / 255.0, bf = b / 255.0;
    double mx = rf > gf ? (rf > bf ? rf : bf) : (gf > bf ? gf : bf);
    double mn = rf < gf ? (rf < bf ? rf : bf) : (gf < bf ? gf : bf);
    double d = mx - mn, hue = 0, sat, third;

    if (d > 0) {
        if (mx == rf)
            hue = fmod((gf - bf) / d, 6.0);
        else if (mx == gf)
            hue = (bf - rf) / d + 2;
        else
            hue = (rf - gf) / d + 4;
        hue *= 60;
        if (hue < 0)
            hue += 360;
    }
    if (hsv) {
        sat = mx > 0 ? d / mx : 0;
        third = mx;
    } else {
        third = (mx + mn) / 2;
        sat = d > 0 ? d / (1 - fabs(2 * third - 1)) : 0;
    }
    *h = (int)(hue + 0.5) % 360;
    *s = (int)(sat * 100 + 0.5);
    *l = (int)(third * 100 + 0.5);
}

/*
 * Writes color c in format index fmt (see cp_formats) into out.
 */
static void cp_format(COLORREF c, int fmt, char *out, size_t size)
{
    int r = GetRValue(c), g = GetGValue(c), b = GetBValue(c), h, s, l;

    switch (fmt) {
    case 1:
        _snprintf(out, size, "rgb(%d, %d, %d)", r, g, b);
        break;
    case 2:
    case 3:
        cp_hue(r, g, b, fmt == 3, &h, &s, &l);
        _snprintf(out, size, "%s(%d, %d%%, %d%%)", fmt == 2 ? "hsl" : "hsv", h, s, l);
        break;
    case 4: {
        int mx = r > g ? (r > b ? r : b) : (g > b ? g : b);
        int k = 255 - mx;
        if (mx == 0)
            _snprintf(out, size, "cmyk(0%%, 0%%, 0%%, 100%%)");
        else
            _snprintf(out, size, "cmyk(%d%%, %d%%, %d%%, %d%%)", (mx - r) * 100 / mx,
                      (mx - g) * 100 / mx, (mx - b) * 100 / mx, (k * 100 + 127) / 255);
        break;
    }
    case 5:
        _snprintf(out, size, "%lu", (unsigned long)((r << 16) | (g << 8) | b));
        break;
    default:
        _snprintf(out, size, "#%02X%02X%02X", r, g, b);
        break;
    }
    out[size - 1] = '\0';
}

/*
 * Reads the color of the screen pixel at x, y. Returns CLR_INVALID if
 * the point is not on the screen.
 */
static COLORREF cp_pixel(int x, int y)
{
    HDC screen = GetDC(NULL);
    COLORREF c = GetPixel(screen, x, y);

    ReleaseDC(NULL, screen);
    return c;
}

/*
 * Writes all formats of c, and copies format fmt unless no_copy.
 * Returns the exit code.
 */
static int cp_result(COLORREF c, int fmt, BOOL no_copy)
{
    char text[64];
    size_t i;

    for (i = 0; i < sizeof cp_formats / sizeof cp_formats[0]; i++) {
        cp_format(c, (int)i, text, sizeof text);
        printf("%-5s %s\n", cp_formats[i], text);
    }
    if (!no_copy) {
        DWORD err;
        cp_format(c, fmt, text, sizeof text);
        err = nb_clip_set_text(text);
        if (err != NO_ERROR) {
            nb_win_error("colorpick", "cannot copy to the clipboard", err);
            return 1;
        }
        printf("Copied %s to the clipboard.\n", text);
    }
    return 0;
}

/*
 * Shows the color under the mouse until a click, ENTER or ESC. Returns
 * TRUE and the color for a pick, FALSE for ESC.
 */
static BOOL cp_track(COLORREF *picked)
{
    POINT p;
    char hex[16], line[96];

    /* Wait until the keys of the command line are up. */
    while ((GetAsyncKeyState(VK_RETURN) & 0x8000) || (GetAsyncKeyState(VK_LBUTTON) & 0x8000))
        Sleep(20);
    fprintf(stderr, "Move the mouse. Left button or ENTER picks; ESC stops.\n");
    for (;;) {
        COLORREF c;
        GetCursorPos(&p);
        c = cp_pixel(p.x, p.y);
        if (c != CLR_INVALID) {
            cp_format(c, 0, hex, sizeof hex);
            _snprintf(line, sizeof line, "\r%5ld,%5ld  %s  rgb(%3d, %3d, %3d)   ", p.x, p.y, hex,
                      GetRValue(c), GetGValue(c), GetBValue(c));
            line[sizeof line - 1] = '\0';
            fputs(line, stderr);
        }
        if (GetAsyncKeyState(VK_ESCAPE) & 0x8000) {
            fputs("\n", stderr);
            return FALSE;
        }
        if (c != CLR_INVALID &&
            ((GetAsyncKeyState(VK_LBUTTON) & 0x8000) || (GetAsyncKeyState(VK_RETURN) & 0x8000))) {
            fputs("\n", stderr);
            *picked = c;
            return TRUE;
        }
        Sleep(30);
    }
}

/*
 * Entry function of the "colorpick" applet.
 */
int nb_applet_colorpick(int argc, char **argv)
{
    struct nb_getopt go;
    unsigned long x = 0, y = 0, rgb = 0;
    BOOL have_x = FALSE, have_y = FALSE, have_rgb = FALSE, no_copy = FALSE, bad = FALSE;
    COLORREF c;
    int ch, fmt = 0;
    size_t i;

    memset(&go, 0, sizeof go);
    while ((ch = nb_getopt(argc, argv, "f:nx:y:r:", &go)) != -1) {
        switch (ch) {
        case 'f':
            fmt = -1;
            for (i = 0; i < sizeof cp_formats / sizeof cp_formats[0]; i++)
                if (lstrcmpiA(go.arg, cp_formats[i]) == 0)
                    fmt = (int)i;
            bad |= fmt < 0;
            break;
        case 'n': no_copy = TRUE; break;
        case 'x': have_x = nb_parse_ulong(go.arg, &x); bad |= !have_x; break;
        case 'y': have_y = nb_parse_ulong(go.arg, &y); bad |= !have_y; break;
        case 'r': {
            const char *t = go.arg[0] == '#' ? go.arg + 1 : go.arg;
            char *end;
            rgb = strtoul(t, &end, 16);
            have_rgb = lstrlenA(t) == 6 && *end == '\0';
            bad |= !have_rgb;
            break;
        }
        default: bad = TRUE; break;
        }
    }
    if (bad || go.index < argc || have_x != have_y || (have_x && have_rgb)) {
        fprintf(stderr, "Usage: colorpick [-x X -y Y | -r RRGGBB] [-f hex|rgb|hsl|hsv|cmyk|dec] "
                        "[-n]\n");
        return 2;
    }
    if (have_rgb) {
        c = RGB((rgb >> 16) & 255, (rgb >> 8) & 255, rgb & 255);
    } else if (have_x) {
        c = cp_pixel((int)x, (int)y);
        if (c == CLR_INVALID) {
            fprintf(stderr, "colorpick: the point %lu,%lu is not on the screen\n", x, y);
            return 1;
        }
    } else if (!cp_track(&c)) {
        return 1;
    }
    return cp_result(c, fmt, no_copy);
}
