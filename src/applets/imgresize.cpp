/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * imgresize.cpp - The "imgresize" applet. Resizes pictures in one step,
 * as the Image Resizer of PowerToys does.
 *
 * Usage: imgresize [-s small|medium|large|phone] [-w W] [-h H] [-p percent]
 *                  [-f fit|fill|stretch] [-k] [-r] [-o folder]
 *                  [-n pattern] [-t same|jpg|png|bmp|gif|tif] [-q quality]
 *                  file...
 *   -s  A size: small 854x480, medium 1366x768 (the default), large
 *       1920x1080, phone 320x568.
 *   -w, -h  A custom size in pixels. With one of them only, the other
 *       follows the aspect ratio.
 *   -p  A custom size in percent of the original.
 *   -f  fit (the default) keeps the aspect ratio inside the size. fill
 *       fills the size and cuts the edges. stretch ignores the aspect
 *       ratio.
 *   -k  Make pictures smaller only, never larger.
 *   -r  Replace the original files.
 *   -o  Write the new files into this folder.
 *   -n  The new file name. %1 is the original name, %2 the size name,
 *       %3 and %4 the selected width and height, %5 and %6 the actual
 *       width and height. The default is "%1 (%2)".
 *   -t  The file type of the new files. The default is the type of the
 *       original.
 *   -q  The JPEG quality, 1 to 100. The default is 90.
 *
 * The applet reads and writes BMP on all versions of Windows. With GDI+
 * (Windows XP and later, or its redistributable), it also reads and
 * writes JPEG, PNG, GIF and TIFF. Without GDI+, it reads JPEG and GIF
 * with OleLoadPicture and writes BMP.
 *
 * The resampler is a separable filter: an area average for a smaller
 * picture and a linear interpolation for a larger one.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>
#include <ole2.h>
#include <olectl.h>

#include "../applet.h"
#include "../lib/nbutil.h"

/* A picture as top-down 0x00RRGGBB pixels. */
struct ir_image {
    DWORD *px;  /* The pixels. */
    int w, h;   /* The size. */
};

/* One source pixel and its weight (16.16 fixed point) for the filter. */
struct ir_tap {
    int index;   /* Source column or row. */
    int weight;  /* Weight; the weights of one output pixel add to 65536. */
};

/* The taps of each output pixel on one axis. */
struct ir_axis {
    struct ir_tap *taps;  /* All taps. */
    int *first;           /* For each output pixel: its first tap. */
    int *count;           /* For each output pixel: its number of taps. */
};

/* GdiplusStartupInput. */
struct ir_gdip_input {
    UINT32 version;
    void *callback;
    BOOL no_thread;
    BOOL no_codecs;
};

/* EncoderParameters with one parameter. */
struct ir_encoder_params {
    UINT count;
    GUID guid;
    ULONG values;
    ULONG type;
    void *value;
};

typedef int(WINAPI *ir_startup_fn)(ULONG_PTR *, const struct ir_gdip_input *, void *);
typedef void(WINAPI *ir_shutdown_fn)(ULONG_PTR);
typedef int(WINAPI *ir_from_file_fn)(const WCHAR *, void **);
typedef int(WINAPI *ir_to_hbitmap_fn)(void *, HBITMAP *, DWORD);
typedef int(WINAPI *ir_from_scan0_fn)(int, int, int, int, BYTE *, void **);
typedef int(WINAPI *ir_save_fn)(void *, const WCHAR *, const CLSID *, const void *);
typedef int(WINAPI *ir_dispose_fn)(void *);
typedef int(WINAPI *ir_format_fn)(void *, GUID *);
typedef HRESULT(WINAPI *ir_stream_fn)(HGLOBAL, BOOL, IStream **);
typedef HRESULT(WINAPI *ir_olepic_fn)(IStream *, LONG, BOOL, REFIID, void **);

/* The GDI+ functions, or NULL. */
static struct {
    ULONG_PTR token;
    ir_shutdown_fn shutdown;
    ir_from_file_fn from_file;
    ir_to_hbitmap_fn to_hbitmap;
    ir_from_scan0_fn from_scan0;
    ir_save_fn save;
    ir_dispose_fn dispose;
    ir_format_fn format;
} gp;

/* The file types: extension, GDI+ format GUID data1, encoder data1. */
static const struct {
    const char *ext;
    DWORD format;
    DWORD encoder;
} ir_types[] = {
    {"bmp", 0xb96b3cab, 0x557cf400}, {"jpg", 0xb96b3cae, 0x557cf401},
    {"jpeg", 0xb96b3cae, 0x557cf401}, {"gif", 0xb96b3cb0, 0x557cf402},
    {"tif", 0xb96b3cb1, 0x557cf405}, {"tiff", 0xb96b3cb1, 0x557cf405},
    {"png", 0xb96b3caf, 0x557cf406},
};

/* The sizes of PowerToys Image Resizer. */
static const struct {
    const char *name;
    int w, h;
} ir_sizes[] = {
    {"small", 854, 480}, {"medium", 1366, 768}, {"large", 1920, 1080}, {"phone", 320, 568},
};

/*
 * Starts GDI+ if Windows has it. Returns TRUE if it is available.
 */
static BOOL ir_gdip_start(void)
{
    ir_startup_fn startup = (ir_startup_fn)(void *)nb_proc("gdiplus.dll", "GdiplusStartup");
    struct ir_gdip_input in = {1, NULL, FALSE, FALSE};

    if (startup == NULL || startup(&gp.token, &in, NULL) != 0)
        return FALSE;
    gp.shutdown = (ir_shutdown_fn)(void *)nb_proc("gdiplus.dll", "GdiplusShutdown");
    gp.from_file = (ir_from_file_fn)(void *)nb_proc("gdiplus.dll", "GdipCreateBitmapFromFile");
    gp.to_hbitmap =
        (ir_to_hbitmap_fn)(void *)nb_proc("gdiplus.dll", "GdipCreateHBITMAPFromBitmap");
    gp.from_scan0 = (ir_from_scan0_fn)(void *)nb_proc("gdiplus.dll", "GdipCreateBitmapFromScan0");
    gp.save = (ir_save_fn)(void *)nb_proc("gdiplus.dll", "GdipSaveImageToFile");
    gp.dispose = (ir_dispose_fn)(void *)nb_proc("gdiplus.dll", "GdipDisposeImage");
    gp.format = (ir_format_fn)(void *)nb_proc("gdiplus.dll", "GdipGetImageRawFormat");
    if (gp.from_file == NULL || gp.to_hbitmap == NULL || gp.from_scan0 == NULL ||
        gp.save == NULL || gp.dispose == NULL || gp.format == NULL) {
        if (gp.shutdown != NULL)
            gp.shutdown(gp.token);
        memset(&gp, 0, sizeof gp);
        return FALSE;
    }
    return TRUE;
}

/*
 * Copies a bitmap into img as 32-bit top-down pixels. Returns FALSE if
 * there is not sufficient memory.
 */
static BOOL ir_from_hbitmap(HBITMAP bmp, struct ir_image *img)
{
    BITMAP bm;
    BITMAPINFO bi;
    HDC dc;
    int rows;

    if (GetObjectA(bmp, sizeof bm, &bm) == 0 || bm.bmWidth <= 0 || bm.bmHeight == 0)
        return FALSE;
    img->w = bm.bmWidth;
    img->h = bm.bmHeight < 0 ? -bm.bmHeight : bm.bmHeight;
    img->px = (DWORD *)nb_alloc((size_t)img->w * img->h * 4);
    if (img->px == NULL)
        return FALSE;
    memset(&bi, 0, sizeof bi);
    bi.bmiHeader.biSize = sizeof bi.bmiHeader;
    bi.bmiHeader.biWidth = img->w;
    bi.bmiHeader.biHeight = -img->h;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    dc = GetDC(NULL);
    rows = GetDIBits(dc, bmp, 0, img->h, img->px, &bi, DIB_RGB_COLORS);
    ReleaseDC(NULL, dc);
    if (rows <= 0) {
        nb_free(img->px);
        img->px = NULL;
        return FALSE;
    }
    return TRUE;
}

/*
 * Reads a JPEG or GIF file with OleLoadPicture (no GDI+). Returns a
 * bitmap, or NULL.
 */
static HBITMAP ir_ole_load(const char *path)
{
    static const IID iid_picture = {0x7BF80980, 0xBF32, 0x101A,
                                    {0x8B, 0xBB, 0x00, 0xAA, 0x00, 0x30, 0x0C, 0xAB}};
    ir_stream_fn make_stream = (ir_stream_fn)(void *)nb_proc("ole32.dll", "CreateStreamOnHGlobal");
    ir_olepic_fn load = (ir_olepic_fn)(void *)nb_proc("oleaut32.dll", "OleLoadPicture");
    HANDLE f;
    HGLOBAL mem;
    DWORD size, got = 0;
    IStream *stream = NULL;
    IPicture *pic = NULL;
    OLE_HANDLE h = 0;
    HBITMAP copy = NULL;
    void *p;

    if (make_stream == NULL || load == NULL)
        return NULL;
    f = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (f == INVALID_HANDLE_VALUE)
        return NULL;
    size = GetFileSize(f, NULL);
    mem = size != INVALID_FILE_SIZE ? GlobalAlloc(GMEM_MOVEABLE, size) : NULL;
    if (mem != NULL && (p = GlobalLock(mem)) != NULL) {
        ReadFile(f, p, size, &got, NULL);
        GlobalUnlock(mem);
    }
    CloseHandle(f);
    if (mem == NULL || got != size) {
        if (mem != NULL)
            GlobalFree(mem);
        return NULL;
    }
    if (FAILED(make_stream(mem, TRUE, &stream))) {
        GlobalFree(mem);
        return NULL;
    }
    if (SUCCEEDED(load(stream, (LONG)size, FALSE, iid_picture, (void **)&pic)) &&
        SUCCEEDED(pic->get_Handle(&h)) && h != 0)
        copy = (HBITMAP)CopyImage((HANDLE)(UINT_PTR)h, IMAGE_BITMAP, 0, 0, LR_CREATEDIBSECTION);
    if (pic != NULL)
        pic->Release();
    stream->Release();
    return copy;
}

/*
 * Converts an ANSI path to UTF-16 for GDI+.
 */
static void ir_wide(const char *path, WCHAR *out)
{
    if (MultiByteToWideChar(CP_ACP, 0, path, -1, out, MAX_PATH) == 0)
        out[0] = 0;
}

/*
 * Reads a picture file into img. *type gets the index of its type in
 * ir_types. Returns FALSE if the applet cannot read the file.
 */
static BOOL ir_load(const char *path, struct ir_image *img, int *type)
{
    HBITMAP bmp = NULL;
    BOOL ok;
    size_t i;

    *type = 0;
    if (gp.from_file != NULL) {
        WCHAR wpath[MAX_PATH];
        void *gimg = NULL;
        ir_wide(path, wpath);
        if (gp.from_file(wpath, &gimg) == 0) {
            GUID f;
            if (gp.format(gimg, &f) == 0)
                for (i = 0; i < sizeof ir_types / sizeof ir_types[0]; i++)
                    if (ir_types[i].format == f.Data1) {
                        *type = (int)i;
                        break;
                    }
            gp.to_hbitmap(gimg, &bmp, 0xFFFFFFFF);
            gp.dispose(gimg);
        }
    }
    if (bmp == NULL) {
        const char *ext = strrchr(path, '.');
        if (ext != NULL && lstrcmpiA(ext, ".bmp") == 0) {
            bmp = (HBITMAP)LoadImageA(NULL, path, IMAGE_BITMAP, 0, 0,
                                      LR_LOADFROMFILE | LR_CREATEDIBSECTION);
        } else {
            bmp = ir_ole_load(path);
            for (i = 0; ext != NULL && i < sizeof ir_types / sizeof ir_types[0]; i++)
                if (lstrcmpiA(ext + 1, ir_types[i].ext) == 0)
                    *type = (int)i;
        }
    }
    if (bmp == NULL)
        return FALSE;
    ok = ir_from_hbitmap(bmp, img);
    DeleteObject(bmp);
    return ok;
}

/*
 * Releases the tables of one axis.
 */
static void ir_axis_free(struct ir_axis *a)
{
    nb_free(a->taps);
    nb_free(a->first);
    nb_free(a->count);
    memset(a, 0, sizeof *a);
}

/*
 * Makes the filter taps that map src pixels (from offset, span pixels
 * used) to dst pixels. A smaller picture gets an area average; a
 * larger one gets a linear interpolation. Returns FALSE if there is not
 * sufficient memory.
 */
static BOOL ir_axis_make(struct ir_axis *a, int src, double offset, double span, int dst)
{
    double scale = span / dst;
    int max_taps = (int)(scale > 1 ? scale + 3 : 3), i, n = 0;

    a->taps = (struct ir_tap *)nb_alloc((size_t)dst * max_taps * sizeof *a->taps);
    a->first = (int *)nb_alloc((size_t)dst * sizeof(int));
    a->count = (int *)nb_alloc((size_t)dst * sizeof(int));
    if (a->taps == NULL || a->first == NULL || a->count == NULL) {
        ir_axis_free(a);
        return FALSE;
    }
    for (i = 0; i < dst; i++) {
        int start = n, total = 0, j, lo, hi;
        a->first[i] = n;
        if (scale > 1) {
            /* Area average: the source span of this output pixel. */
            double s0 = offset + i * scale, s1 = s0 + scale;
            lo = (int)s0;
            hi = (int)s1;
            if (hi >= src)
                hi = src - 1;
            for (j = lo; j <= hi && n - start < max_taps; j++) {
                double l = j > s0 ? j : s0, r = j + 1 < s1 ? j + 1 : s1;
                int w = (int)((r - l) / scale * 65536 + 0.5);
                if (w <= 0)
                    continue;
                a->taps[n].index = j;
                a->taps[n].weight = w;
                total += w;
                n++;
            }
        } else {
            /* Linear interpolation between the two nearest pixels. */
            double c = offset + (i + 0.5) * scale - 0.5;
            double f;
            if (c < 0)
                c = 0;
            if (c > src - 1)
                c = src - 1;
            lo = (int)c;
            f = c - lo;
            hi = lo + 1 < src ? lo + 1 : lo;
            a->taps[n].index = lo;
            a->taps[n].weight = (int)((1 - f) * 65536 + 0.5);
            total += a->taps[n++].weight;
            if (hi != lo && f > 0) {
                a->taps[n].index = hi;
                a->taps[n].weight = 65536 - total;
                total += a->taps[n++].weight;
            }
        }
        if (n == start) {
            a->taps[n].index = offset + i * scale < src ? (int)(offset + i * scale) : src - 1;
            a->taps[n].weight = 65536;
            total = 65536;
            n++;
        }
        /* Put the rounding error on the first tap. */
        a->taps[start].weight += 65536 - total;
        a->count[i] = n - start;
    }
    return TRUE;
}

/*
 * Resamples the rectangle (sx, sy, sw, sh) of src into dst (its w and
 * h set). Returns FALSE if there is not sufficient memory.
 */
static BOOL ir_resample(const struct ir_image *src, double sx, double sy, double sw, double sh,
                        struct ir_image *dst)
{
    struct ir_axis ax, ay;
    DWORD *mid;
    int x, y, k;

    memset(&ax, 0, sizeof ax);
    memset(&ay, 0, sizeof ay);
    dst->px = (DWORD *)nb_alloc((size_t)dst->w * dst->h * 4);
    mid = (DWORD *)nb_alloc((size_t)dst->w * src->h * 4);
    if (dst->px == NULL || mid == NULL || !ir_axis_make(&ax, src->w, sx, sw, dst->w) ||
        !ir_axis_make(&ay, src->h, sy, sh, dst->h)) {
        nb_free(mid);
        nb_free(dst->px);
        dst->px = NULL;
        ir_axis_free(&ax);
        ir_axis_free(&ay);
        return FALSE;
    }
    /* Horizontal pass: each source row into dst->w columns. */
    for (y = 0; y < src->h; y++) {
        const DWORD *row = src->px + (size_t)y * src->w;
        DWORD *out = mid + (size_t)y * dst->w;
        for (x = 0; x < dst->w; x++) {
            const struct ir_tap *t = ax.taps + ax.first[x];
            unsigned r = 0, g = 0, b = 0;
            for (k = 0; k < ax.count[x]; k++) {
                DWORD p = row[t[k].index];
                unsigned w = (unsigned)t[k].weight;
                r += ((p >> 16) & 255) * w;
                g += ((p >> 8) & 255) * w;
                b += (p & 255) * w;
            }
            out[x] = (((r + 32768) >> 16) << 16) | (((g + 32768) >> 16) << 8) |
                     ((b + 32768) >> 16);
        }
    }
    /* Vertical pass: dst->h rows from the rows of the first pass. */
    for (y = 0; y < dst->h; y++) {
        const struct ir_tap *t = ay.taps + ay.first[y];
        DWORD *out = dst->px + (size_t)y * dst->w;
        for (x = 0; x < dst->w; x++) {
            unsigned r = 0, g = 0, b = 0;
            for (k = 0; k < ay.count[y]; k++) {
                DWORD p = mid[(size_t)t[k].index * dst->w + x];
                unsigned w = (unsigned)t[k].weight;
                r += ((p >> 16) & 255) * w;
                g += ((p >> 8) & 255) * w;
                b += (p & 255) * w;
            }
            r = (r + 32768) >> 16;
            g = (g + 32768) >> 16;
            b = (b + 32768) >> 16;
            out[x] = ((r > 255 ? 255 : r) << 16) | ((g > 255 ? 255 : g) << 8) |
                     (b > 255 ? 255 : b);
        }
    }
    nb_free(mid);
    ir_axis_free(&ax);
    ir_axis_free(&ay);
    return TRUE;
}

/*
 * Writes img as a 24-bit BMP file. Returns NO_ERROR or a Windows error
 * code.
 */
static DWORD ir_save_bmp(const char *path, const struct ir_image *img)
{
    BITMAPFILEHEADER fh;
    BITMAPINFOHEADER ih;
    int stride = (img->w * 3 + 3) & ~3, x, y;
    BYTE *row = (BYTE *)nb_alloc(stride);
    DWORD put, err = NO_ERROR;
    HANDLE f;

    if (row == NULL)
        return ERROR_NOT_ENOUGH_MEMORY;
    f = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) {
        nb_free(row);
        return GetLastError();
    }
    memset(&fh, 0, sizeof fh);
    memset(&ih, 0, sizeof ih);
    fh.bfType = 0x4D42;
    fh.bfOffBits = sizeof fh + sizeof ih;
    fh.bfSize = fh.bfOffBits + (DWORD)stride * img->h;
    ih.biSize = sizeof ih;
    ih.biWidth = img->w;
    ih.biHeight = img->h;
    ih.biPlanes = 1;
    ih.biBitCount = 24;
    ih.biCompression = BI_RGB;
    ih.biSizeImage = (DWORD)stride * img->h;
    if (!WriteFile(f, &fh, sizeof fh, &put, NULL) || !WriteFile(f, &ih, sizeof ih, &put, NULL))
        err = GetLastError();
    for (y = img->h - 1; y >= 0 && err == NO_ERROR; y--) {
        const DWORD *src = img->px + (size_t)y * img->w;
        for (x = 0; x < img->w; x++) {
            row[x * 3] = (BYTE)src[x];
            row[x * 3 + 1] = (BYTE)(src[x] >> 8);
            row[x * 3 + 2] = (BYTE)(src[x] >> 16);
        }
        if (!WriteFile(f, row, stride, &put, NULL))
            err = GetLastError();
    }
    CloseHandle(f);
    nb_free(row);
    return err;
}

/*
 * Writes img in the file type type (an index of ir_types). Uses GDI+
 * for types other than BMP. Returns NO_ERROR or a Windows error code.
 */
static DWORD ir_save(const char *path, const struct ir_image *img, int type, ULONG quality)
{
    static const GUID quality_guid = {0x1d5be4b5, 0xfa4a, 0x452d,
                                      {0x9c, 0xdd, 0x5d, 0xb3, 0x51, 0x05, 0xe7, 0xeb}};
    CLSID enc = {0x557cf400, 0x1a04, 0x11d3, {0x9a, 0x73, 0x00, 0x00, 0xf8, 0x1e, 0xf3, 0x2e}};
    struct ir_encoder_params params;
    WCHAR wpath[MAX_PATH];
    void *gimg = NULL;
    int st;

    if (gp.save == NULL || ir_types[type].encoder == 0x557cf400)
        return ir_save_bmp(path, img);
    if (gp.from_scan0(img->w, img->h, img->w * 4, 0x22009 /* 32bppRGB */, (BYTE *)img->px,
                      &gimg) != 0)
        return ERROR_NOT_ENOUGH_MEMORY;
    enc.Data1 = ir_types[type].encoder;
    params.count = 1;
    params.guid = quality_guid;
    params.values = 1;
    params.type = 4; /* EncoderParameterValueTypeLong */
    params.value = &quality;
    ir_wide(path, wpath);
    st = gp.save(gimg, wpath, &enc, ir_types[type].encoder == 0x557cf401 ? &params : NULL);
    gp.dispose(gimg);
    return st == 0 ? NO_ERROR : ERROR_WRITE_FAULT;
}

/* The settings of one run. */
static struct {
    int w, h;            /* The selected size (0: from the other side). */
    int percent;         /* Percent size, or 0. */
    const char *size_name; /* The name for %2. */
    char fit;            /* 'f' fit, 'l' fill, 's' stretch. */
    BOOL shrink_only;    /* -k */
    BOOL replace;        /* -r */
    const char *folder;  /* -o, or NULL. */
    const char *pattern; /* -n */
    int type;            /* Index in ir_types, or -1 for the same type. */
    ULONG quality;       /* -q */
} ir;

/*
 * Makes the output path of a picture from the -n pattern.
 */
static void ir_out_path(const char *in, int type, int aw, int ah, char *out)
{
    char dir[MAX_PATH], base[MAX_PATH], name[MAX_PATH];
    const char *slash = in, *p, *dot;
    int o = 0;

    for (p = in; *p != '\0'; p++)
        if (*p == '\\' || *p == '/' || *p == ':')
            slash = p + 1;
    lstrcpynA(dir, in, (int)(slash - in) + 1);
    if (ir.folder != NULL) {
        lstrcpynA(dir, ir.folder, sizeof dir - 1);
        if (dir[0] != '\0' && dir[lstrlenA(dir) - 1] != '\\' && dir[lstrlenA(dir) - 1] != '/')
            lstrcatA(dir, "\\");
    }
    lstrcpynA(base, slash, sizeof base);
    dot = strrchr(base, '.');
    if (dot != NULL)
        base[dot - base] = '\0';
    if (ir.replace) {
        _snprintf(out, MAX_PATH, "%s%s.%s", dir, base, ir_types[type].ext);
        out[MAX_PATH - 1] = '\0';
        return;
    }
    for (p = ir.pattern; *p != '\0' && o < MAX_PATH - 16; p++) {
        if (p[0] == '%' && p[1] >= '1' && p[1] <= '6') {
            switch (p[1]) {
            case '1': o += _snprintf(name + o, MAX_PATH - 16 - o, "%s", base); break;
            case '2': o += _snprintf(name + o, MAX_PATH - 16 - o, "%s", ir.size_name); break;
            case '3': o += _snprintf(name + o, MAX_PATH - 16 - o, "%d", ir.w); break;
            case '4': o += _snprintf(name + o, MAX_PATH - 16 - o, "%d", ir.h); break;
            case '5': o += _snprintf(name + o, MAX_PATH - 16 - o, "%d", aw); break;
            default: o += _snprintf(name + o, MAX_PATH - 16 - o, "%d", ah); break;
            }
            if (o < 0 || o > MAX_PATH - 16)
                o = MAX_PATH - 16;
            p++;
        } else {
            name[o++] = *p;
        }
    }
    name[o] = '\0';
    _snprintf(out, MAX_PATH, "%s%s.%s", dir, name, ir_types[type].ext);
    out[MAX_PATH - 1] = '\0';
}

/*
 * Resizes one file. Returns TRUE on success.
 */
static BOOL ir_one(const char *path)
{
    struct ir_image src = {NULL, 0, 0}, dst = {NULL, 0, 0};
    double sx = 0, sy = 0, sw, sh;
    int type, tw, th, out_type;
    char out[MAX_PATH];
    DWORD err;

    if (!ir_load(path, &src, &type)) {
        fprintf(stderr, "imgresize: cannot read %s\n", path);
        return FALSE;
    }
    sw = src.w;
    sh = src.h;
    if (ir.percent > 0) {
        tw = (int)((double)src.w * ir.percent / 100 + 0.5);
        th = (int)((double)src.h * ir.percent / 100 + 0.5);
    } else {
        tw = ir.w;
        th = ir.h;
        if (tw == 0)
            tw = (int)((double)src.w * th / src.h + 0.5);
        if (th == 0)
            th = (int)((double)src.h * tw / src.w + 0.5);
        if (ir.fit == 'f' && ir.w > 0 && ir.h > 0) {
            double s = (double)tw / src.w < (double)th / src.h ? (double)tw / src.w
                                                                 : (double)th / src.h;
            tw = (int)(src.w * s + 0.5);
            th = (int)(src.h * s + 0.5);
        } else if (ir.fit == 'l' && ir.w > 0 && ir.h > 0) {
            /* Fill: cut the source to the aspect ratio of the target. */
            double ta = (double)tw / th, sa = (double)src.w / src.h;
            if (sa > ta) {
                sw = src.h * ta;
                sx = (src.w - sw) / 2;
            } else {
                sh = src.w / ta;
                sy = (src.h - sh) / 2;
            }
        }
    }
    if (tw < 1)
        tw = 1;
    if (th < 1)
        th = 1;
    if (ir.shrink_only && (tw > src.w || th > src.h)) {
        printf("%s: %dx%d, not larger\n", path, src.w, src.h);
        nb_free(src.px);
        return TRUE;
    }
    dst.w = tw;
    dst.h = th;
    if (!ir_resample(&src, sx, sy, sw, sh, &dst)) {
        fprintf(stderr, "imgresize: not sufficient memory for %s\n", path);
        nb_free(src.px);
        return FALSE;
    }
    out_type = ir.type >= 0 ? ir.type : type;
    if (gp.save == NULL && ir_types[out_type].encoder != 0x557cf400)
        out_type = 0; /* Without GDI+, only BMP. */
    ir_out_path(path, out_type, tw, th, out);
    err = ir_save(out, &dst, out_type, ir.quality);
    nb_free(src.px);
    nb_free(dst.px);
    if (err != NO_ERROR) {
        nb_win_error("imgresize", out, err);
        return FALSE;
    }
    if (ir.replace && lstrcmpiA(out, path) != 0)
        DeleteFileA(path);
    printf("%s -> %s (%dx%d)\n", path, out, tw, th);
    return TRUE;
}

/*
 * Writes the usage text to standard error.
 */
static void ir_usage(void)
{
    fprintf(stderr,
            "Usage: imgresize [-s small|medium|large|phone] [-w W] [-h H] [-p percent]\n"
            "                 [-f fit|fill|stretch] [-k] [-r] [-o folder] [-n pattern]\n"
            "                 [-t same|jpg|png|bmp|gif|tif] [-q quality] file...\n");
}

/*
 * Entry function of the "imgresize" applet.
 */
int nb_applet_imgresize(int argc, char **argv)
{
    struct nb_getopt go;
    unsigned long v;
    BOOL bad = FALSE;
    int c, i, failed = 0, files = 0;
    size_t k;

    memset(&go, 0, sizeof go);
    memset(&ir, 0, sizeof ir);
    ir.w = 1366;
    ir.h = 768;
    ir.size_name = "medium";
    ir.fit = 'f';
    ir.pattern = "%1 (%2)";
    ir.type = -1;
    ir.quality = 90;
    {
        BOOL custom_w = FALSE, custom_h = FALSE;
        while ((c = nb_getopt(argc, argv, "s:w:h:p:f:kro:n:t:q:", &go)) != -1) {
            switch (c) {
            case 's':
                bad = TRUE;
                for (k = 0; k < sizeof ir_sizes / sizeof ir_sizes[0]; k++)
                    if (lstrcmpiA(go.arg, ir_sizes[k].name) == 0) {
                        ir.w = ir_sizes[k].w;
                        ir.h = ir_sizes[k].h;
                        ir.size_name = ir_sizes[k].name;
                        bad = FALSE;
                    }
                break;
            case 'w':
                bad |= !nb_parse_ulong(go.arg, &v) || v < 1 || v > 65535;
                ir.w = (int)v;
                custom_w = TRUE;
                break;
            case 'h':
                bad |= !nb_parse_ulong(go.arg, &v) || v < 1 || v > 65535;
                ir.h = (int)v;
                custom_h = TRUE;
                break;
            case 'p':
                bad |= !nb_parse_ulong(go.arg, &v) || v < 1 || v > 1000;
                ir.percent = (int)v;
                ir.size_name = "custom";
                break;
            case 'f':
                ir.fit = lstrcmpiA(go.arg, "fill") == 0      ? 'l'
                         : lstrcmpiA(go.arg, "stretch") == 0 ? 's'
                         : lstrcmpiA(go.arg, "fit") == 0     ? 'f'
                                                             : 0;
                bad |= ir.fit == 0;
                break;
            case 'k': ir.shrink_only = TRUE; break;
            case 'r': ir.replace = TRUE; break;
            case 'o': ir.folder = go.arg; break;
            case 'n': ir.pattern = go.arg; break;
            case 't':
                if (lstrcmpiA(go.arg, "same") == 0) {
                    ir.type = -1;
                    break;
                }
                ir.type = -2;
                for (k = 0; k < sizeof ir_types / sizeof ir_types[0]; k++)
                    if (lstrcmpiA(go.arg, ir_types[k].ext) == 0)
                        ir.type = (int)k;
                bad |= ir.type == -2;
                break;
            case 'q':
                bad |= !nb_parse_ulong(go.arg, &v) || v < 1 || v > 100;
                ir.quality = v;
                break;
            default: bad = TRUE; break;
            }
        }
        if (custom_w || custom_h) {
            ir.size_name = "custom";
            if (!custom_w)
                ir.w = 0;
            if (!custom_h)
                ir.h = 0;
        }
    }
    if (bad || go.index >= argc) {
        ir_usage();
        return 2;
    }
    ir_gdip_start();
    for (i = go.index; i < argc; i++) {
        WIN32_FIND_DATAA fd;
        HANDLE h;
        const char *name = argv[i], *p;
        char dir[MAX_PATH], full[MAX_PATH];
        for (p = argv[i]; *p != '\0'; p++)
            if (*p == '\\' || *p == '/' || *p == ':')
                name = p + 1;
        lstrcpynA(dir, argv[i], (int)(name - argv[i]) + 1);
        /* Each argument can be a wildcard. */
        h = FindFirstFileA(argv[i], &fd);
        if (h == INVALID_HANDLE_VALUE) {
            fprintf(stderr, "imgresize: %s does not exist\n", argv[i]);
            failed++;
            continue;
        }
        do {
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
                continue;
            _snprintf(full, sizeof full, "%s%s", dir, fd.cFileName);
            full[sizeof full - 1] = '\0';
            files++;
            if (!ir_one(full))
                failed++;
        } while (FindNextFileA(h, &fd));
        FindClose(h);
    }
    if (gp.shutdown != NULL)
        gp.shutdown(gp.token);
    return failed > 0 || files == 0 ? 1 : 0;
}
