/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * fonts.cpp - The "fonts" applet. Shows the installed fonts.
 *
 * The functions are the same as those of the font list of FontView
 * and SysExporter.
 *
 * Usage: fonts [-f] [-c] [text]
 *   -f    Show the font files from the registry, not the font families.
 *   -c    Write CSV.
 *   text  Show only the fonts whose name contains this text.
 *
 * Without -f, the applet asks GDI for each font family and each script
 * (character set) of the family.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbutil.h"

/* The options and the state of the applet. */
struct ft_state {
    BOOL csv;         /* -c */
    const char *text; /* The filter text, or "". */
    DWORD count;      /* The number of rows shown. */
};

/*
 * Returns the name of the font type: TrueType, raster or vector.
 */
static const char *ft_type(DWORD type, const LOGFONTA *lf)
{
    if (type & TRUETYPE_FONTTYPE)
        return "TrueType";
    if (type & RASTER_FONTTYPE)
        return "Raster";
    if (lf->lfOutPrecision == OUT_STROKE_PRECIS)
        return "Vector";
    return "Other";
}

/*
 * Returns the name of the pitch and the family of a font.
 */
static const char *ft_pitch(BYTE pf)
{
    if ((pf & 3) == FIXED_PITCH)
        return "Fixed";
    if ((pf & 3) == VARIABLE_PITCH)
        return "Variable";
    switch (pf & 0xF0) {
    case FF_MODERN:
        return "Fixed";
    default:
        return "Variable";
    }
}

/*
 * EnumFontFamiliesExA callback: writes one row for each family and
 * script.
 */
static int CALLBACK ft_family(const LOGFONTA *lf, const TEXTMETRICA *tm, DWORD type, LPARAM param)
{
    const ENUMLOGFONTEXA *elf = (const ENUMLOGFONTEXA *)lf;
    struct ft_state *st = (struct ft_state *)param;
    const char *name = (const char *)elf->elfFullName;
    const char *style = (const char *)elf->elfStyle;
    const char *script = (const char *)elf->elfScript;
    char height[16];

    if (!nb_contains(name, st->text) && !nb_contains(lf->lfFaceName, st->text))
        return 1;
    sprintf(height, "%ld", (long)tm->tmHeight);
    st->count++;
    if (st->csv) {
        nb_csv_field(lf->lfFaceName, FALSE);
        nb_csv_field(name, FALSE);
        nb_csv_field(style, FALSE);
        nb_csv_field(script, FALSE);
        nb_csv_field(ft_type(type, lf), FALSE);
        nb_csv_field(ft_pitch(lf->lfPitchAndFamily), FALSE);
        nb_csv_field(height, TRUE);
        return 1;
    }
    printf("%-32.32s %-12.12s %-12.12s %-9s %s\n", lf->lfFaceName, style, script,
           ft_type(type, lf), ft_pitch(lf->lfPitchAndFamily));
    return 1;
}

/*
 * Writes the font files that the registry lists. Returns the exit code.
 */
static int ft_files(struct ft_state *st)
{
    const char *key = nb_is_win9x() ? "Software\\Microsoft\\Windows\\CurrentVersion\\Fonts"
                                    : "Software\\Microsoft\\Windows NT\\CurrentVersion\\Fonts";
    char name[256], file[MAX_PATH], dir[MAX_PATH], path[MAX_PATH * 2];
    DWORD i, nlen, flen, type;
    HKEY hk;

    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, key, 0, KEY_READ, &hk) != ERROR_SUCCESS) {
        fprintf(stderr, "fonts: cannot open HKLM\\%s\n", key);
        return 1;
    }
    GetWindowsDirectoryA(dir, sizeof dir);
    if (st->csv)
        printf("\"Name\",\"File\",\"Path\",\"Exists\"\n");
    else
        printf("%-48s %s\n", "Name", "File");
    for (i = 0;; i++) {
        nlen = sizeof name;
        flen = sizeof file;
        if (RegEnumValueA(hk, i, name, &nlen, NULL, &type, (BYTE *)file, &flen) !=
            ERROR_SUCCESS)
            break;
        if (type != REG_SZ && type != REG_EXPAND_SZ)
            continue;
        file[flen < sizeof file ? flen : sizeof file - 1] = '\0';
        if (!nb_contains(name, st->text) && !nb_contains(file, st->text))
            continue;
        if (strchr(file, '\\') != NULL)
            lstrcpynA(path, file, sizeof path);
        else
            sprintf(path, "%s\\Fonts\\%s", dir, file);
        st->count++;
        if (st->csv) {
            nb_csv_field(name, FALSE);
            nb_csv_field(file, FALSE);
            nb_csv_field(path, FALSE);
            nb_csv_field(GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES ? "Yes" : "No",
                         TRUE);
        } else {
            printf("%-48.48s %s\n", name, file);
        }
    }
    RegCloseKey(hk);
    return 0;
}

/*
 * Entry function of the "fonts" applet.
 */
int nb_applet_fonts(int argc, char **argv)
{
    struct ft_state st;
    struct nb_getopt go;
    BOOL files = FALSE, bad = FALSE;
    LOGFONTA lf;
    HDC dc;
    int c, rc = 0;

    memset(&st, 0, sizeof st);
    st.text = "";
    memset(&go, 0, sizeof go);
    while ((c = nb_getopt(argc, argv, "fc", &go)) != -1) {
        if (c == 'f')
            files = TRUE;
        else if (c == 'c')
            st.csv = TRUE;
        else
            bad = TRUE;
    }
    if (bad || argc - go.index > 1) {
        fprintf(stderr, "Usage: fonts [-f] [-c] [text]\n"
                        "  -f    Show the font files from the registry.\n"
                        "  -c    Write CSV.\n"
                        "  text  Show only the fonts that contain this text.\n");
        return 2;
    }
    if (go.index < argc)
        st.text = argv[go.index];

    if (files) {
        rc = ft_files(&st);
    } else {
        if (st.csv)
            printf("\"Family\",\"Full name\",\"Style\",\"Script\",\"Type\",\"Pitch\","
                   "\"Height\"\n");
        else
            printf("%-32s %-12s %-12s %-9s %s\n", "Family", "Style", "Script", "Type", "Pitch");
        memset(&lf, 0, sizeof lf);
        lf.lfCharSet = DEFAULT_CHARSET;
        dc = GetDC(NULL);
        EnumFontFamiliesExA(dc, &lf, (FONTENUMPROCA)ft_family, (LPARAM)&st, 0);
        ReleaseDC(NULL, dc);
    }
    if (!st.csv && rc == 0)
        printf("\n%lu fonts\n", (unsigned long)st.count);
    return rc;
}
