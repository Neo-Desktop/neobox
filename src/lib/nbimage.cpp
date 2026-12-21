/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * nbimage.cpp - Picture files through GDI+, LoadImage or
 * OleLoadPicture.
 */
#include "nbimage.h"

#include <string.h>
#include <ole2.h>
#include <olectl.h>

#include "nbutil.h"

/* GdiplusStartupInput. */
struct nbi_gdip_input {
    UINT32 version;  /* 1. */
    void *callback;  /* The debug callback, or NULL. */
    BOOL no_thread;  /* FALSE: GDI+ makes its background thread. */
    BOOL no_codecs;  /* FALSE: GDI+ loads the external codecs. */
};

typedef int(WINAPI *nbi_startup_fn)(ULONG_PTR *, const struct nbi_gdip_input *, void *);
typedef HRESULT(WINAPI *nbi_stream_fn)(HGLOBAL, BOOL, IStream **);
typedef HRESULT(WINAPI *nbi_olepic_fn)(IStream *, LONG, BOOL, REFIID, void **);

static struct nb_gdip nbi_gp;  /* The GDI+ functions. */
static BOOL nbi_started;       /* GDI+ started. */

/*
 * Starts GDI+ if Windows has it. Returns TRUE if it is available.
 * More calls do nothing.
 */
BOOL nb_gdip_start(void)
{
    nbi_startup_fn startup;
    struct nbi_gdip_input in = {1, NULL, FALSE, FALSE};
    struct nb_gdip *gp = &nbi_gp;

    if (nbi_started)
        return TRUE;
    startup = (nbi_startup_fn)(void *)nb_proc("gdiplus.dll", "GdiplusStartup");
    if (startup == NULL || startup(&gp->token, &in, NULL) != 0)
        return FALSE;
    gp->shutdown = (decltype(gp->shutdown))(void *)nb_proc("gdiplus.dll", "GdiplusShutdown");
    gp->from_file = (decltype(gp->from_file))(void *)nb_proc("gdiplus.dll", "GdipCreateBitmapFromFile");
    gp->to_hbitmap =
        (decltype(gp->to_hbitmap))(void *)nb_proc("gdiplus.dll", "GdipCreateHBITMAPFromBitmap");
    gp->from_scan0 =
        (decltype(gp->from_scan0))(void *)nb_proc("gdiplus.dll", "GdipCreateBitmapFromScan0");
    gp->save = (decltype(gp->save))(void *)nb_proc("gdiplus.dll", "GdipSaveImageToFile");
    gp->dispose = (decltype(gp->dispose))(void *)nb_proc("gdiplus.dll", "GdipDisposeImage");
    gp->format = (decltype(gp->format))(void *)nb_proc("gdiplus.dll", "GdipGetImageRawFormat");
    if (gp->from_file == NULL || gp->to_hbitmap == NULL || gp->from_scan0 == NULL ||
        gp->save == NULL || gp->dispose == NULL || gp->format == NULL) {
        if (gp->shutdown != NULL)
            gp->shutdown(gp->token);
        memset(gp, 0, sizeof *gp);
        return FALSE;
    }
    nbi_started = TRUE;
    return TRUE;
}

/*
 * Stops GDI+ after nb_gdip_start.
 */
void nb_gdip_stop(void)
{
    if (nbi_started && nbi_gp.shutdown != NULL)
        nbi_gp.shutdown(nbi_gp.token);
    memset(&nbi_gp, 0, sizeof nbi_gp);
    nbi_started = FALSE;
}

/*
 * Returns the GDI+ functions, or NULL if GDI+ did not start.
 */
const struct nb_gdip *nb_gdip(void)
{
    return nbi_started ? &nbi_gp : NULL;
}

/*
 * Converts an ANSI path into UTF-16 (MAX_PATH characters) for GDI+.
 */
void nb_wide_path(const char *path, WCHAR *out)
{
    if (MultiByteToWideChar(CP_ACP, 0, path, -1, out, MAX_PATH) == 0)
        out[0] = 0;
}

/*
 * Reads a JPEG or GIF file with OleLoadPicture (no GDI+). Returns a
 * bitmap, or NULL.
 */
static HBITMAP nbi_ole_load(const char *path)
{
    static const IID iid_picture = {0x7BF80980, 0xBF32, 0x101A,
                                    {0x8B, 0xBB, 0x00, 0xAA, 0x00, 0x30, 0x0C, 0xAB}};
    nbi_stream_fn make_stream = (nbi_stream_fn)(void *)nb_proc("ole32.dll", "CreateStreamOnHGlobal");
    nbi_olepic_fn load = (nbi_olepic_fn)(void *)nb_proc("oleaut32.dll", "OleLoadPicture");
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
 * Reads a picture file into a new bitmap. Uses GDI+ if nb_gdip_start
 * started it. *format gets Data1 of the GDI+ raw format GUID, or 0
 * without GDI+. Returns NULL if neobox cannot read the file.
 */
HBITMAP nb_image_load(const char *path, DWORD *format)
{
    const struct nb_gdip *gp = nb_gdip();
    const char *ext = strrchr(path, '.');
    HBITMAP bmp = NULL;

    *format = 0;
    if (gp != NULL) {
        WCHAR wpath[MAX_PATH];
        void *gimg = NULL;
        nb_wide_path(path, wpath);
        if (gp->from_file(wpath, &gimg) == 0) {
            GUID f;
            if (gp->format(gimg, &f) == 0)
                *format = f.Data1;
            gp->to_hbitmap(gimg, &bmp, 0xFFFFFFFF);
            gp->dispose(gimg);
        }
    }
    if (bmp != NULL)
        return bmp;
    *format = 0;
    if (ext != NULL && lstrcmpiA(ext, ".bmp") == 0)
        return (HBITMAP)LoadImageA(NULL, path, IMAGE_BITMAP, 0, 0,
                                   LR_LOADFROMFILE | LR_CREATEDIBSECTION);
    return nbi_ole_load(path);
}
