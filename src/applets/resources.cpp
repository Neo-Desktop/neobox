/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * resources.cpp - The "resources" applet. Shows the resources of a
 * program or a DLL (icons, bitmaps, dialogs, strings, versions and
 * others), and saves them to files.
 *
 * The functions are the same as those of ResourcesExtract and
 * IconsExtract.
 *
 * Usage: resources [-t type] [-x folder] [-c] file
 *   -t  Show only this type: a name (icon, bitmap, dialog, string,
 *       version, manifest, ...) or a number.
 *   -x  Save each resource into this folder. Icons and cursors become
 *       .ico and .cur files, bitmaps become .bmp files, and the other
 *       resources become .bin files.
 *   -c  Write CSV.
 *
 * The applet loads the file as data (LOAD_LIBRARY_AS_DATAFILE). It
 * does not run code from the file.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbutil.h"

/* The standard resource types, with their names and file extensions. */
static const struct {
    WORD id;
    const char *name;
} rx_types[] = {
    {1, "cursor"},     {2, "bitmap"},     {3, "icon"},        {4, "menu"},
    {5, "dialog"},     {6, "string"},     {7, "fontdir"},     {8, "font"},
    {9, "accelerator"}, {10, "rcdata"},   {11, "messagetable"}, {12, "group_cursor"},
    {14, "group_icon"}, {16, "version"},  {17, "dlginclude"}, {19, "plugplay"},
    {20, "vxd"},       {21, "anicursor"}, {22, "aniicon"},    {23, "html"},
    {24, "manifest"},
};

/* The options and the state of the applet. */
struct rx_state {
    HMODULE mod;          /* The file, loaded as data. */
    const char *folder;   /* -x, or NULL. */
    BOOL csv;             /* -c */
    LPCSTR type_filter;   /* -t as a resource type, or NULL. */
    char type_text[64];   /* The text of the current type. */
    unsigned long count;  /* The number of resources. */
    unsigned long saved;  /* The number of files saved. */
    unsigned long failed; /* The number of files not saved. */
};

/*
 * Writes the text of a resource type or name: the name of a standard
 * type, "#n" for a number, or the string.
 */
static void rx_text(LPCSTR id, BOOL is_type, char *out, size_t size)
{
    size_t i;

    if (IS_INTRESOURCE(id)) {
        WORD n = (WORD)(ULONG_PTR)id;
        if (is_type) {
            for (i = 0; i < sizeof rx_types / sizeof rx_types[0]; i++) {
                if (rx_types[i].id == n) {
                    lstrcpynA(out, rx_types[i].name, (int)size);
                    return;
                }
            }
        }
        sprintf(out, "#%u", (unsigned)n);
        return;
    }
    lstrcpynA(out, id, (int)size);
}

/*
 * Changes the -t text into a resource type: a standard type name, a
 * number, or a string type. Returns NULL for an empty text.
 */
static LPCSTR rx_parse_type(const char *text)
{
    unsigned long n;
    size_t i;

    if (*text == '#')
        text++;
    if (nb_parse_ulong(text, &n) && n > 0 && n < 65536)
        return MAKEINTRESOURCEA(n);
    for (i = 0; i < sizeof rx_types / sizeof rx_types[0]; i++) {
        if (lstrcmpiA(rx_types[i].name, text) == 0)
            return MAKEINTRESOURCEA(rx_types[i].id);
    }
    return text;
}

/*
 * Returns TRUE if two resource types or names are the same.
 */
static BOOL rx_same(LPCSTR a, LPCSTR b)
{
    if (IS_INTRESOURCE(a) || IS_INTRESOURCE(b))
        return a == b;
    return lstrcmpiA(a, b) == 0;
}

/*
 * Writes size bytes to a new file. Returns FALSE on failure.
 */
static BOOL rx_write(const char *path, const void *a, DWORD alen, const void *b, DWORD blen)
{
    HANDLE h = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL,
                           NULL);
    DWORD written;
    BOOL ok;

    if (h == INVALID_HANDLE_VALUE)
        return FALSE;
    ok = WriteFile(h, a, alen, &written, NULL) && written == alen;
    if (ok && blen > 0)
        ok = WriteFile(h, b, blen, &written, NULL) && written == blen;
    CloseHandle(h);
    return ok;
}

/*
 * Gets the data of one resource. Returns NULL if the resource is not
 * there, and sets *size.
 */
static const BYTE *rx_data(HMODULE mod, LPCSTR type, LPCSTR name, WORD lang, DWORD *size)
{
    HRSRC r = FindResourceExA(mod, type, name, lang);
    HGLOBAL g;

    *size = 0;
    if (r == NULL)
        return NULL;
    g = LoadResource(mod, r);
    if (g == NULL)
        return NULL;
    *size = SizeofResource(mod, r);
    return (const BYTE *)LockResource(g);
}

#pragma pack(push, 1)
/* One entry of an icon group resource (GRPICONDIRENTRY). */
struct rx_group_entry {
    BYTE width, height, colors, reserved;
    WORD planes, bits;
    DWORD bytes;
    WORD id;
};

/* One entry of an .ico file (ICONDIRENTRY). */
struct rx_file_entry {
    BYTE width, height, colors, reserved;
    WORD planes, bits;
    DWORD bytes;
    DWORD offset;
};
#pragma pack(pop)

/*
 * Saves an icon or cursor group as an .ico or .cur file: the group
 * header, then each image from the RT_ICON or RT_CURSOR resources.
 * Returns FALSE on failure.
 */
static BOOL rx_save_group(HMODULE mod, const BYTE *group, DWORD gsize, LPCSTR image_type,
                          WORD lang, const char *path)
{
    WORD count = gsize >= 6 ? *(const WORD *)(group + 4) : 0;
    const struct rx_group_entry *ge = (const struct rx_group_entry *)(group + 6);
    BYTE *out;
    DWORD total, offset, i;
    BOOL ok;

    if (count == 0 || 6 + (DWORD)count * sizeof *ge > gsize)
        return FALSE;
    total = 6 + count * sizeof(struct rx_file_entry);
    for (i = 0; i < count; i++)
        total += ge[i].bytes;
    out = (BYTE *)nb_alloc(total);
    if (out == NULL)
        return FALSE;
    memcpy(out, group, 6);
    offset = 6 + count * sizeof(struct rx_file_entry);
    for (i = 0; i < count; i++) {
        struct rx_file_entry *fe = (struct rx_file_entry *)(out + 6) + i;
        DWORD isize;
        const BYTE *img = rx_data(mod, image_type, MAKEINTRESOURCEA(ge[i].id), lang, &isize);
        if (img == NULL)
            img = rx_data(mod, image_type, MAKEINTRESOURCEA(ge[i].id), 0, &isize);
        if (img == NULL || isize > ge[i].bytes)
            isize = 0;
        memcpy(fe, &ge[i], 12);
        fe->bytes = isize;
        fe->offset = offset;
        if (isize > 0)
            memcpy(out + offset, img, isize);
        offset += isize;
    }
    ok = rx_write(path, out, offset, NULL, 0);
    nb_free(out);
    return ok;
}

/*
 * Saves a bitmap resource as a .bmp file: a BITMAPFILEHEADER, then the
 * resource. Returns FALSE on failure.
 */
static BOOL rx_save_bitmap(const BYTE *data, DWORD size, const char *path)
{
    BITMAPFILEHEADER fh;
    const BITMAPINFOHEADER *bi = (const BITMAPINFOHEADER *)data;
    DWORD colors, header;

    if (size < sizeof *bi)
        return FALSE;
    colors = bi->biClrUsed;
    if (colors == 0 && bi->biBitCount <= 8)
        colors = 1UL << bi->biBitCount;
    header = bi->biSize + colors * 4;
    if (bi->biCompression == BI_BITFIELDS && bi->biSize == sizeof *bi)
        header += 12;
    memset(&fh, 0, sizeof fh);
    fh.bfType = 0x4D42; /* "BM" */
    fh.bfSize = sizeof fh + size;
    fh.bfOffBits = sizeof fh + header;
    return rx_write(path, &fh, sizeof fh, data, size);
}

/*
 * Changes characters that a file name cannot have into "_".
 */
static void rx_clean(char *name)
{
    for (; *name != '\0'; name++) {
        if (strchr("\\/:*?\"<>|#", *name) != NULL)
            *name = '_';
    }
}

/*
 * EnumResourceLanguagesA callback: writes one resource and saves it
 * with -x.
 */
static BOOL CALLBACK rx_lang(HMODULE mod, LPCSTR type, LPCSTR name, WORD lang, LONG_PTR param)
{
    struct rx_state *st = (struct rx_state *)param;
    char name_text[256], lang_text[16], size_text[16], path[MAX_PATH * 2];
    const BYTE *data;
    DWORD size;

    rx_text(name, FALSE, name_text, sizeof name_text);
    sprintf(lang_text, "%u", (unsigned)lang);
    data = rx_data(mod, type, name, lang, &size);
    sprintf(size_text, "%lu", (unsigned long)size);
    st->count++;
    if (st->csv) {
        nb_csv_field(st->type_text, FALSE);
        nb_csv_field(name_text, FALSE);
        nb_csv_field(lang_text, FALSE);
        nb_csv_field(size_text, TRUE);
    } else {
        printf("%-14s %-28s %6s %10s\n", st->type_text, name_text, lang_text, size_text);
    }
    if (st->folder == NULL || data == NULL)
        return TRUE;

    {
        WORD t = IS_INTRESOURCE(type) ? (WORD)(ULONG_PTR)type : 0;
        const char *ext = t == 14 ? "ico" : t == 12 ? "cur" : t == 2 ? "bmp"
                          : t == 24 ? "manifest" : t == 23 ? "html" : "bin";
        char clean_type[64], clean_name[256];
        BOOL ok;

        /* The .ico and .cur files of the groups contain these images. */
        if (t == 1 || t == 3)
            return TRUE;
        lstrcpynA(clean_type, st->type_text, sizeof clean_type);
        lstrcpynA(clean_name, name_text, sizeof clean_name);
        rx_clean(clean_type);
        rx_clean(clean_name);
        sprintf(path, "%s\\%s_%s_%u.%s", st->folder, clean_type, clean_name, (unsigned)lang, ext);
        if (t == 14)
            ok = rx_save_group(mod, data, size, MAKEINTRESOURCEA(3), lang, path);
        else if (t == 12)
            ok = rx_save_group(mod, data, size, MAKEINTRESOURCEA(1), lang, path);
        else if (t == 2)
            ok = rx_save_bitmap(data, size, path);
        else
            ok = rx_write(path, data, size, NULL, 0);
        if (ok)
            st->saved++;
        else
            st->failed++;
    }
    return TRUE;
}

/*
 * EnumResourceNamesA callback: enumerates the languages of each name.
 */
static BOOL CALLBACK rx_name(HMODULE mod, LPCSTR type, LPSTR name, LONG_PTR param)
{
    EnumResourceLanguagesA(mod, type, name, (ENUMRESLANGPROCA)rx_lang, param);
    return TRUE;
}

/*
 * EnumResourceTypesA callback: enumerates the names of each type that
 * the -t option permits.
 */
static BOOL CALLBACK rx_type(HMODULE mod, LPSTR type, LONG_PTR param)
{
    struct rx_state *st = (struct rx_state *)param;

    if (st->type_filter != NULL && !rx_same(type, st->type_filter))
        return TRUE;
    rx_text(type, TRUE, st->type_text, sizeof st->type_text);
    EnumResourceNamesA(mod, type, (ENUMRESNAMEPROCA)rx_name, param);
    return TRUE;
}

/*
 * Entry function of the "resources" applet.
 */
int nb_applet_resources(int argc, char **argv)
{
    static struct rx_state st;
    struct nb_getopt go;
    BOOL bad = FALSE;
    int c;

    memset(&st, 0, sizeof st);
    memset(&go, 0, sizeof go);
    while ((c = nb_getopt(argc, argv, "t:x:c", &go)) != -1) {
        if (c == 't')
            st.type_filter = rx_parse_type(go.arg);
        else if (c == 'x')
            st.folder = go.arg;
        else if (c == 'c')
            st.csv = TRUE;
        else
            bad = TRUE;
    }
    if (bad || argc - go.index != 1) {
        fprintf(stderr, "Usage: resources [-t type] [-x folder] [-c] file\n"
                        "  -t  Show only this type (icon, bitmap, string, version, ...).\n"
                        "  -x  Save each resource into this folder.\n"
                        "  -c  Write CSV.\n");
        return 2;
    }
    if (st.folder != NULL && GetFileAttributesA(st.folder) == INVALID_FILE_ATTRIBUTES &&
        !CreateDirectoryA(st.folder, NULL)) {
        nb_win_error("resources", st.folder, GetLastError());
        return 1;
    }
    st.mod = LoadLibraryExA(argv[go.index], NULL, LOAD_LIBRARY_AS_DATAFILE);
    if (st.mod == NULL) {
        nb_win_error("resources", argv[go.index], GetLastError());
        return 1;
    }
    if (st.csv)
        printf("\"Type\",\"Name\",\"Language\",\"Size\"\n");
    else
        printf("%-14s %-28s %6s %10s\n", "Type", "Name", "Lang", "Size");
    EnumResourceTypesA(st.mod, (ENUMRESTYPEPROCA)rx_type, (LONG_PTR)&st);
    FreeLibrary(st.mod);
    if (!st.csv) {
        printf("\n%lu resources\n", st.count);
        if (st.folder != NULL)
            printf("%lu files saved in %s\n", st.saved, st.folder);
    }
    if (st.failed > 0)
        fprintf(stderr, "resources: %lu files not saved\n", st.failed);
    return st.failed > 0 ? 1 : 0;
}
