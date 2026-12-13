/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * exports.cpp - The "exports" applet. Shows the functions that a DLL or
 * a program exports.
 *
 * The functions are the same as those of DLL Export Viewer.
 *
 * Usage: exports [-c] [-f text] file ...
 *   -c       Write CSV.
 *   -f text  Show only the functions whose name contains this text.
 *
 * The applet reads the PE file itself. It does not load the file, so
 * it can examine 32-bit and 64-bit files on all versions of Windows.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbutil.h"

/* Options of the applet. */
struct ex_opts {
    BOOL csv;           /* -c */
    const char *filter; /* -f */
};

/* A file that is in memory. */
struct ex_file {
    const BYTE *data;
    DWORD size;
    const IMAGE_SECTION_HEADER *sections;
    WORD nsections;
};

/*
 * Writes the usage text to standard error.
 */
static void ex_usage(void)
{
    fprintf(stderr, "Usage: exports [-c] [-f text] file ...\n"
                    "  -c       Write CSV.\n"
                    "  -f text  Show only the functions whose name contains this text.\n");
}

/*
 * Reads a 16-bit or 32-bit little-endian value from the file. Returns 0
 * if the offset is outside the file.
 */
static DWORD ex_u32(const struct ex_file *f, DWORD off)
{
    if (off > f->size || f->size - off < 4)
        return 0;
    return (DWORD)f->data[off] | ((DWORD)f->data[off + 1] << 8) |
           ((DWORD)f->data[off + 2] << 16) | ((DWORD)f->data[off + 3] << 24);
}

/*
 * Reads a 16-bit little-endian value from the file. Returns 0 if the
 * offset is outside the file.
 */
static WORD ex_u16(const struct ex_file *f, DWORD off)
{
    if (off > f->size || f->size - off < 2)
        return 0;
    return (WORD)(f->data[off] | (f->data[off + 1] << 8));
}

/*
 * Changes a relative virtual address to a file offset. Returns FALSE if
 * no section contains the address.
 */
static BOOL ex_rva(const struct ex_file *f, DWORD rva, DWORD *off)
{
    WORD i;
    for (i = 0; i < f->nsections; i++) {
        const IMAGE_SECTION_HEADER *s = &f->sections[i];
        DWORD vsize = s->Misc.VirtualSize ? s->Misc.VirtualSize : s->SizeOfRawData;
        if (rva >= s->VirtualAddress && rva < s->VirtualAddress + vsize) {
            DWORD o = rva - s->VirtualAddress;
            if (o >= s->SizeOfRawData)
                return FALSE;
            *off = s->PointerToRawData + o;
            return *off < f->size;
        }
    }
    return FALSE;
}

/*
 * Copies a zero-terminated string at a relative virtual address into
 * out. Returns FALSE if the string is not in the file.
 */
static BOOL ex_string(const struct ex_file *f, DWORD rva, char *out, size_t size)
{
    DWORD off;
    size_t n = 0;
    if (!ex_rva(f, rva, &off))
        return FALSE;
    while (off + n < f->size && f->data[off + n] != 0 && n + 1 < size) {
        out[n] = (char)f->data[off + n];
        n++;
    }
    out[n] = '\0';
    return TRUE;
}

/*
 * Writes a CSV field: in quotes, with each quote doubled.
 */
static void ex_csv(const char *text, BOOL last)
{
    putchar('"');
    for (; *text != '\0'; text++) {
        if (*text == '"')
            putchar('"');
        putchar(*text);
    }
    putchar('"');
    putchar(last ? '\n' : ',');
}

/*
 * Returns TRUE if text contains filter, ignoring case. A NULL filter
 * matches all text.
 */
static BOOL ex_match(const char *text, const char *filter)
{
    size_t n;
    if (filter == NULL)
        return TRUE;
    n = strlen(filter);
    for (; *text != '\0'; text++)
        if (_strnicmp(text, filter, n) == 0)
            return TRUE;
    return n == 0;
}

/*
 * Shows the exports of one file that is in memory. Returns the number
 * of functions shown, or -1 if the file is not a PE file.
 */
static long ex_show(const struct ex_opts *o, const char *path, const BYTE *data, DWORD size)
{
    struct ex_file f;
    DWORD pe, opt, dir_rva, dir_off, names, ords, funcs, nnames, nfuncs, base, i;
    WORD magic, nsec, optsize;
    DWORD exp_size;
    unsigned long shown = 0;
    char dllname[MAX_PATH];
    BYTE *named;

    f.data = data;
    f.size = size;
    if (size < 0x40 || data[0] != 'M' || data[1] != 'Z')
        return -1;
    pe = ex_u32(&f, 0x3C);
    if (ex_u32(&f, pe) != 0x00004550 /* "PE\0\0" */)
        return -1;
    nsec = ex_u16(&f, pe + 6);
    optsize = ex_u16(&f, pe + 20);
    opt = pe + 24;
    magic = ex_u16(&f, opt);
    if (magic == 0x10B) { /* PE32 */
        dir_rva = ex_u32(&f, opt + 96);
        exp_size = ex_u32(&f, opt + 100);
    } else if (magic == 0x20B) { /* PE32+ */
        dir_rva = ex_u32(&f, opt + 112);
        exp_size = ex_u32(&f, opt + 116);
    } else {
        return -1;
    }
    if (opt + optsize > size || (DWORD)nsec * sizeof(IMAGE_SECTION_HEADER) > size - opt - optsize)
        return -1;
    f.sections = (const IMAGE_SECTION_HEADER *)(data + opt + optsize);
    f.nsections = nsec;
    if (dir_rva == 0 || !ex_rva(&f, dir_rva, &dir_off))
        return 0;

    if (!ex_string(&f, ex_u32(&f, dir_off + 12), dllname, sizeof dllname))
        lstrcpynA(dllname, nb_base_name(path), sizeof dllname);
    base = ex_u32(&f, dir_off + 16);
    nfuncs = ex_u32(&f, dir_off + 20);
    nnames = ex_u32(&f, dir_off + 24);
    if (nfuncs > 0x100000 || nnames > nfuncs)
        return -1;
    if (!ex_rva(&f, ex_u32(&f, dir_off + 28), &funcs) ||
        (nnames > 0 && (!ex_rva(&f, ex_u32(&f, dir_off + 32), &names) ||
                        !ex_rva(&f, ex_u32(&f, dir_off + 36), &ords))))
        return nfuncs == 0 ? 0 : -1;

    if (!o->csv)
        printf("%s (%s, %lu functions)\n", path, dllname, (unsigned long)nfuncs);
    named = (BYTE *)nb_alloc(nfuncs + 1);
    if (named == NULL)
        return -1;
    memset(named, 0, nfuncs + 1);

    /* Functions with names, in the order of the name table. */
    for (i = 0; i < nnames + nfuncs; i++) {
        char name[256], fwd[256], line[32];
        DWORD index, rva;
        if (i < nnames) {
            index = ex_u16(&f, ords + i * 2);
            if (index >= nfuncs || !ex_string(&f, ex_u32(&f, names + i * 4), name, sizeof name))
                continue;
            named[index] = 1;
        } else {
            /* Then the functions that have only an ordinal. */
            index = i - nnames;
            if (named[index])
                continue;
            sprintf(name, "(ordinal %lu)", (unsigned long)(index + base));
        }
        rva = ex_u32(&f, funcs + index * 4);
        if (rva == 0)
            continue;
        fwd[0] = '\0';
        if (rva >= dir_rva && rva < dir_rva + exp_size)
            ex_string(&f, rva, fwd, sizeof fwd); /* A forwarder: "DLL.Function". */
        if (!ex_match(name, o->filter))
            continue;
        shown++;
        sprintf(line, "0x%08lX", (unsigned long)rva);
        if (o->csv) {
            char ord[16];
            sprintf(ord, "%lu", (unsigned long)(index + base));
            ex_csv(path, FALSE);
            ex_csv(name, FALSE);
            ex_csv(ord, FALSE);
            ex_csv(fwd[0] ? "" : line, FALSE);
            ex_csv(fwd, TRUE);
        } else if (fwd[0] != '\0') {
            printf("  %5lu  %-40s -> %s\n", (unsigned long)(index + base), name, fwd);
        } else {
            printf("  %5lu  %-40s %s\n", (unsigned long)(index + base), name, line);
        }
    }
    nb_free(named);
    return (long)shown;
}

/*
 * Reads a file into memory. Returns NULL on error, and the caller
 * releases the memory with nb_free().
 */
static BYTE *ex_read(const char *path, DWORD *size)
{
    HANDLE h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                           OPEN_EXISTING, 0, NULL);
    DWORD n, got = 0;
    BYTE *buf;

    if (h == INVALID_HANDLE_VALUE)
        return NULL;
    n = GetFileSize(h, NULL);
    if (n == 0xFFFFFFFF || n > 512UL * 1024UL * 1024UL) {
        CloseHandle(h);
        return NULL;
    }
    buf = (BYTE *)nb_alloc(n + 1);
    if (buf != NULL && (!ReadFile(h, buf, n, &got, NULL) || got != n)) {
        nb_free(buf);
        buf = NULL;
    }
    CloseHandle(h);
    *size = n;
    return buf;
}

/*
 * Entry function of the "exports" applet.
 */
int nb_applet_exports(int argc, char **argv)
{
    struct ex_opts o;
    struct nb_getopt st;
    int c, i, rc = 0;

    memset(&o, 0, sizeof o);
    memset(&st, 0, sizeof st);
    while ((c = nb_getopt(argc, argv, "cf:", &st)) != -1) {
        switch (c) {
        case 'c': o.csv = TRUE; break;
        case 'f': o.filter = st.arg; break;
        default:
            ex_usage();
            return 2;
        }
    }
    if (st.index >= argc) {
        ex_usage();
        return 2;
    }
    if (o.csv)
        printf("File,Function,Ordinal,Address,Forwarded To\n");
    for (i = st.index; i < argc; i++) {
        char path[MAX_PATH], *part;
        DWORD size = 0;
        BYTE *data;
        long n;

        /* A DLL name without a directory: search like LoadLibrary does. */
        lstrcpynA(path, argv[i], MAX_PATH);
        if (GetFileAttributesA(argv[i]) == INVALID_FILE_ATTRIBUTES)
            if (SearchPathA(NULL, argv[i], ".dll", MAX_PATH, path, &part) == 0)
                lstrcpynA(path, argv[i], MAX_PATH);
        data = ex_read(path, &size);
        if (data == NULL) {
            nb_win_error("exports", path, GetLastError());
            rc = 1;
            continue;
        }
        n = ex_show(&o, path, data, size);
        nb_free(data);
        if (n < 0) {
            fprintf(stderr, "exports: %s: not a valid PE file\n", path);
            rc = 1;
        } else if (!o.csv && n == 0) {
            printf("  (no exported functions)\n");
        }
    }
    return rc;
}
