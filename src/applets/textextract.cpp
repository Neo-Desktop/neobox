/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * textextract.cpp - The "textextract" applet. Reads the text in a part
 * of the screen or in a picture and copies it, as Text Extractor of
 * PowerToys does.
 *
 * Usage: textextract [-n]                Drag a rectangle on the screen.
 *        textextract [-n] -a X,Y,W,H     Read this part of the screen.
 *        textextract [-n] -f FILE        Read a picture file.
 *        textextract -r [-k hotkey]      Stay in the notification area.
 *                                        The hot key (Win+Shift+T)
 *                                        starts a selection.
 *        textextract -x                  Stop the running copy.
 *
 * The applet writes the text and copies it to the clipboard (-n: write
 * only). It uses the OCR engine of Windows (Windows.Media.Ocr) in the
 * languages of the user profile: Windows 10 and later. The WinRT
 * functions load at run time, so that the applet starts on all versions
 * and gives an error on old ones.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbhotkey.h"
#include "../lib/nbimage.h"
#include "../lib/nbresident.h"
#include "../lib/nbscreen.h"
#include "../lib/nbtext.h"
#include "../lib/nbutil.h"

#define TE_HOTKEY 1

typedef HRESULT(WINAPI *te_roinit_fn)(int);
typedef HRESULT(WINAPI *te_factory_fn)(void *, REFIID, void **);
typedef HRESULT(WINAPI *te_mkstr_fn)(const WCHAR *, UINT32, void **);
typedef HRESULT(WINAPI *te_delstr_fn)(void *);
typedef const WCHAR *(WINAPI *te_rawstr_fn)(void *, UINT32 *);

/* The interface IDs of the WinRT types that the applet uses. */
static const IID te_iid_ocr_statics = {0x5bffa85a, 0x3384, 0x3540, {0x99, 0x40, 0x69, 0x91, 0x20, 0xd4, 0x28, 0xa8}};
static const IID te_iid_bitmap_factory = {0xc99feb69, 0x2d62, 0x4d47, {0xa6, 0xb3, 0x4f, 0xdb, 0x6a, 0x07, 0xfd, 0xf8}};
static const IID te_iid_memory_buffer = {0xfbc4dd2a, 0x245b, 0x11e4, {0xaf, 0x98, 0x68, 0x94, 0x23, 0x26, 0x0c, 0xf8}};
static const IID te_iid_byte_access = {0x5b0d3235, 0x4dba, 0x4d44, {0x86, 0x5e, 0x8f, 0x1d, 0x0e, 0x4f, 0xd0, 0x4d}};
static const IID te_iid_async_info = {0x00000036, 0x0000, 0x0000, {0xc0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46}};
static const IID te_iid_closable = {0x30d5a829, 0x7fa4, 0x4026, {0x83, 0xbb, 0xd7, 0x5b, 0xae, 0x4e, 0xa9, 0x9e}};

/* BitmapPlaneDescription. */
struct te_plane {
    INT32 start, width, height, stride; /* The plane layout in bytes and pixels. */
};

/* The WinRT functions of combase.dll. */
static struct {
    te_roinit_fn init;     /* RoInitialize. */
    te_factory_fn factory; /* RoGetActivationFactory. */
    te_mkstr_fn mkstr;     /* WindowsCreateString. */
    te_delstr_fn delstr;   /* WindowsDeleteString. */
    te_rawstr_fn rawstr;   /* WindowsGetStringRawBuffer. */
} te;

/*
 * Returns the function at slot n of the vtable of the COM object obj.
 */
static void *te_slot(void *obj, int n)
{
    return (*(void ***)obj)[n];
}

/*
 * Releases a COM object (slot 2). obj can be NULL.
 */
static void te_release(void *obj)
{
    if (obj != NULL)
        ((ULONG(STDMETHODCALLTYPE *)(void *))te_slot(obj, 2))(obj);
}

/*
 * Asks a COM object for another interface (slot 0). Returns NULL if it
 * does not have it.
 */
static void *te_query(void *obj, const IID *iid)
{
    void *out = NULL;

    if (((HRESULT(STDMETHODCALLTYPE *)(void *, REFIID, void **))te_slot(obj, 0))(obj, *iid, &out) != S_OK)
        return NULL;
    return out;
}

/*
 * Loads the WinRT functions and starts WinRT on this thread. Returns
 * FALSE before Windows 10.
 */
static BOOL te_start(void)
{
    te.init = (te_roinit_fn)(void *)nb_proc("combase.dll", "RoInitialize");
    te.factory = (te_factory_fn)(void *)nb_proc("combase.dll", "RoGetActivationFactory");
    te.mkstr = (te_mkstr_fn)(void *)nb_proc("combase.dll", "WindowsCreateString");
    te.delstr = (te_delstr_fn)(void *)nb_proc("combase.dll", "WindowsDeleteString");
    te.rawstr = (te_rawstr_fn)(void *)nb_proc("combase.dll", "WindowsGetStringRawBuffer");
    if (te.init == NULL || te.factory == NULL || te.mkstr == NULL || te.delstr == NULL ||
        te.rawstr == NULL || !nb_nt_at_least(10, 0))
        return FALSE;
    /* RO_INIT_MULTITHREADED: the async operation completes on a pool thread. */
    te.init(1);
    return TRUE;
}

/*
 * Gets the activation factory of a WinRT class with the interface iid.
 * Returns NULL on failure.
 */
static void *te_get_factory(const WCHAR *cls, const IID *iid)
{
    void *name = NULL, *f = NULL;

    if (te.mkstr(cls, (UINT32)lstrlenW(cls), &name) != S_OK)
        return NULL;
    if (te.factory(name, *iid, &f) != S_OK)
        f = NULL;
    te.delstr(name);
    return f;
}

/*
 * Waits for an IAsyncOperation and gets its result (slot 8). Returns
 * NULL on failure.
 */
static void *te_await(void *op)
{
    void *info = te_query(op, &te_iid_async_info), *result = NULL;
    int status = 0, i;

    if (info == NULL)
        return NULL;
    /* get_Status is slot 7 of IAsyncInfo: 0 started, 1 completed. */
    for (i = 0; i < 3000; i++) {
        ((HRESULT(STDMETHODCALLTYPE *)(void *, int *))te_slot(info, 7))(info, &status);
        if (status != 0)
            break;
        Sleep(10);
    }
    te_release(info);
    if (status != 1)
        return NULL;
    if (((HRESULT(STDMETHODCALLTYPE *)(void *, void **))te_slot(op, 8))(op, &result) != S_OK)
        return NULL;
    return result;
}

/*
 * Closes a WinRT object through IClosable (slot 6), then releases it.
 */
static void te_close(void *obj)
{
    void *c;

    if (obj == NULL)
        return;
    c = te_query(obj, &te_iid_closable);
    if (c != NULL) {
        ((HRESULT(STDMETHODCALLTYPE *)(void *))te_slot(c, 6))(c);
        te_release(c);
    }
    te_release(obj);
}

/*
 * Makes a SoftwareBitmap (BGRA8) from a bitmap. Returns NULL on
 * failure.
 */
static void *te_software_bitmap(HBITMAP bmp)
{
    void *factory = te_get_factory(L"Windows.Graphics.Imaging.SoftwareBitmap", &te_iid_bitmap_factory);
    void *sb = NULL, *buf = NULL, *mem = NULL, *ref = NULL, *access = NULL;
    struct te_plane plane;
    BITMAPINFO bi;
    BITMAP bm;
    BYTE *bytes = NULL;
    UINT32 cap = 0;
    HDC dc;
    int h;
    BOOL ok = FALSE;

    if (factory == NULL || GetObjectA(bmp, sizeof bm, &bm) == 0)
        goto done;
    h = bm.bmHeight < 0 ? -bm.bmHeight : bm.bmHeight;
    /* ISoftwareBitmapFactory::Create (slot 6): Bgra8 = 87. */
    if (((HRESULT(STDMETHODCALLTYPE *)(void *, int, INT32, INT32, void **))te_slot(factory, 6))(
            factory, 87, bm.bmWidth, h, &sb) != S_OK)
        goto done;
    /* ISoftwareBitmap::LockBuffer (slot 15): Write = 2. */
    if (((HRESULT(STDMETHODCALLTYPE *)(void *, int, void **))te_slot(sb, 15))(sb, 2, &buf) != S_OK)
        goto done;
    /* IBitmapBuffer::GetPlaneDescription (slot 7). */
    if (((HRESULT(STDMETHODCALLTYPE *)(void *, INT32, struct te_plane *))te_slot(buf, 7))(buf, 0, &plane) !=
        S_OK)
        goto done;
    mem = te_query(buf, &te_iid_memory_buffer);
    /* IMemoryBuffer::CreateReference (slot 6). */
    if (mem == NULL ||
        ((HRESULT(STDMETHODCALLTYPE *)(void *, void **))te_slot(mem, 6))(mem, &ref) != S_OK)
        goto done;
    access = te_query(ref, &te_iid_byte_access);
    /* IMemoryBufferByteAccess::GetBuffer (slot 3). */
    if (access == NULL ||
        ((HRESULT(STDMETHODCALLTYPE *)(void *, BYTE **, UINT32 *))te_slot(access, 3))(access, &bytes, &cap) !=
            S_OK ||
        cap < (UINT32)(plane.start + plane.stride * h))
        goto done;
    memset(&bi, 0, sizeof bi);
    bi.bmiHeader.biSize = sizeof bi.bmiHeader;
    bi.bmiHeader.biWidth = plane.stride / 4;
    bi.bmiHeader.biHeight = -h;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    dc = GetDC(NULL);
    ok = GetDIBits(dc, bmp, 0, (UINT)h, bytes + plane.start, &bi, DIB_RGB_COLORS) > 0;
    ReleaseDC(NULL, dc);
done:
    te_release(access);
    te_close(ref);
    te_release(mem);
    te_close(buf);
    te_release(factory);
    if (!ok) {
        te_release(sb);
        sb = NULL;
    }
    return sb;
}

/*
 * Reads the text in the bitmap into out (UTF-8). Returns NO_ERROR, or
 * an error code.
 */
static DWORD te_ocr(HBITMAP bmp, struct nb_sbuf *out)
{
    void *statics = te_get_factory(L"Windows.Media.Ocr.OcrEngine", &te_iid_ocr_statics);
    void *engine = NULL, *sb = NULL, *op = NULL, *result = NULL, *text = NULL;
    DWORD err = ERROR_NOT_SUPPORTED;

    if (statics == NULL)
        return ERROR_NOT_SUPPORTED;
    /* IOcrEngineStatics::TryCreateFromUserProfileLanguages (slot 10). */
    ((HRESULT(STDMETHODCALLTYPE *)(void *, void **))te_slot(statics, 10))(statics, &engine);
    if (engine == NULL) {
        fprintf(stderr, "textextract: Windows has no OCR language of the user profile\n");
        goto done;
    }
    sb = te_software_bitmap(bmp);
    err = ERROR_NOT_ENOUGH_MEMORY;
    if (sb == NULL)
        goto done;
    /* IOcrEngine::RecognizeAsync (slot 6). */
    err = ERROR_INVALID_DATA;
    if (((HRESULT(STDMETHODCALLTYPE *)(void *, void *, void **))te_slot(engine, 6))(engine, sb, &op) != S_OK)
        goto done;
    result = te_await(op);
    /* IOcrResult::get_Text (slot 8). */
    if (result != NULL &&
        ((HRESULT(STDMETHODCALLTYPE *)(void *, void **))te_slot(result, 8))(result, &text) == S_OK) {
        UINT32 len = 0;
        const WCHAR *w = te.rawstr(text, &len);
        int n = WideCharToMultiByte(CP_UTF8, 0, w, (int)len, NULL, 0, NULL, NULL);
        char *u = n > 0 ? (char *)nb_alloc((size_t)n) : NULL;
        if (u != NULL) {
            WideCharToMultiByte(CP_UTF8, 0, w, (int)len, u, n, NULL, NULL);
            nb_sb_add(out, u, (size_t)n);
            nb_free(u);
        }
        te.delstr(text);
        err = NO_ERROR;
    }
done:
    te_release(result);
    te_release(op);
    te_close(sb);
    te_release(engine);
    te_release(statics);
    return err;
}

/*
 * Copies the screen rectangle r into a new bitmap. Returns NULL on
 * failure.
 */
static HBITMAP te_grab(const RECT *r)
{
    struct nb_memdc m;
    HDC screen;
    HBITMAP out;

    if (!nb_memdc_make(&m, r->right - r->left, r->bottom - r->top))
        return NULL;
    screen = GetDC(NULL);
    BitBlt(m.dc, 0, 0, m.w, m.h, screen, r->left, r->top, SRCCOPY);
    ReleaseDC(NULL, screen);
    /* Take the bitmap out of the memory DC, so that it stays. */
    SelectObject(m.dc, m.old);
    DeleteDC(m.dc);
    out = m.bmp;
    return out;
}

/*
 * Reads the text of the bitmap, writes it, and copies it if copy is
 * TRUE. Returns the exit code.
 */
static int te_run(HBITMAP bmp, BOOL copy)
{
    struct nb_sbuf text = {NULL, 0, 0, FALSE};
    DWORD err = te_ocr(bmp, &text);

    DeleteObject(bmp);
    if (err != NO_ERROR) {
        if (err == ERROR_NOT_SUPPORTED)
            fprintf(stderr, "textextract: the OCR engine of Windows is not available\n");
        else
            nb_win_error("textextract", "the OCR failed", err);
        nb_sb_free(&text);
        return 1;
    }
    printf("%s\n", nb_sb_text(&text));
    if (copy && text.len > 0)
        nb_clip_set_utf8(nb_sb_text(&text));
    nb_sb_free(&text);
    return 0;
}

/* The resident textextract applet. */
class te_app final : public nb_resident {
public:
    /*
     * Makes the applet for the hot key text key.
     */
    explicit te_app(const char *key) : nb_resident("textextract"), hotkey(key) {}

protected:
    /*
     * Registers the hot key.
     */
    BOOL on_start(void) override { return nb_hotkey_register(wnd_, TE_HOTKEY, hotkey, "textextract"); }

    /*
     * Starts a selection and copies its text.
     */
    void on_hotkey(int id) override
    {
        RECT r;
        HBITMAP bmp;
        if (id == TE_HOTKEY && nb_select_rect(&r) && (bmp = te_grab(&r)) != NULL)
            te_run(bmp, TRUE);
    }

private:
    const char *hotkey; /* The hot key text. */
};

/*
 * Writes the usage text and returns 2.
 */
static int te_usage(void)
{
    fprintf(stderr, "Usage: textextract [-n] [-a X,Y,W,H | -f FILE]\n"
                    "       textextract -r [-k hotkey]\n"
                    "       textextract -x\n");
    return 2;
}

/*
 * Entry function of the "textextract" applet.
 */
int nb_applet_textextract(int argc, char **argv)
{
    struct nb_getopt go;
    const char *area = NULL, *file = NULL, *key = "Win+Shift+T";
    BOOL copy = TRUE, resident = FALSE;
    HBITMAP bmp = NULL;
    RECT r;
    int c, rc;

    if (argc == 2 && strcmp(argv[1], "-x") == 0)
        return nb_resident::stop("textextract");
    memset(&go, 0, sizeof go);
    while ((c = nb_getopt(argc, argv, "na:f:rk:", &go)) != -1) {
        switch (c) {
        case 'n': copy = FALSE; break;
        case 'a': area = go.arg; break;
        case 'f': file = go.arg; break;
        case 'r': resident = TRUE; break;
        case 'k': key = go.arg; break;
        default: return te_usage();
        }
    }
    if (go.index != argc || (area != NULL && file != NULL) ||
        (resident && (area != NULL || file != NULL || !copy)))
        return te_usage();
    if (area != NULL) {
        long v[4];
        char *p = (char *)area;
        for (c = 0; c < 4; c++) {
            v[c] = strtol(p, &p, 10);
            if (c < 3 && *p++ != ',')
                return te_usage();
        }
        if (*p != '\0' || v[2] <= 0 || v[3] <= 0)
            return te_usage();
        SetRect(&r, (int)v[0], (int)v[1], (int)(v[0] + v[2]), (int)(v[1] + v[3]));
    }
    if (!te_start()) {
        fprintf(stderr, "textextract: the OCR engine needs Windows 10 or later\n");
        return 1;
    }
    if (resident) {
        te_app app(key);
        return app.run("neobox textextract (Win+Shift+T)");
    }
    if (file != NULL) {
        DWORD format;
        nb_gdip_start();
        bmp = nb_image_load(file, &format);
        if (bmp == NULL) {
            fprintf(stderr, "textextract: cannot read the picture %s\n", file);
            nb_gdip_stop();
            return 1;
        }
    } else {
        if (area == NULL && !nb_select_rect(&r))
            return 1;
        bmp = te_grab(&r);
        if (bmp == NULL) {
            fprintf(stderr, "textextract: cannot copy the screen\n");
            return 1;
        }
    }
    rc = te_run(bmp, copy);
    nb_gdip_stop();
    return rc;
}
