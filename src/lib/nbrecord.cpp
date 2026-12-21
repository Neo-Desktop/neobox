/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * nbrecord.cpp - Screen recording to AVI or GIF files. See nbrecord.h.
 */
#include "nbrecord.h"

#include <string.h>
#include <vfw.h>

#include "nbutil.h"

typedef void(WINAPI *nb_avi_init_fn)(void);
typedef HRESULT(WINAPI *nb_avi_open_fn)(PAVIFILE *, LPCSTR, UINT, LPCLSID);
typedef HRESULT(WINAPI *nb_avi_create_fn)(PAVIFILE, PAVISTREAM *, AVISTREAMINFOA *);
typedef HRESULT(WINAPI *nb_avi_compress_fn)(PAVISTREAM *, PAVISTREAM, AVICOMPRESSOPTIONS *, CLSID *);
typedef HRESULT(WINAPI *nb_avi_format_fn)(PAVISTREAM, LONG, LPVOID, LONG);
typedef HRESULT(WINAPI *nb_avi_write_fn)(PAVISTREAM, LONG, LONG, LPVOID, LONG, DWORD, LONG *, LONG *);
typedef ULONG(WINAPI *nb_avi_release_fn)(void *);

/*
 * Returns a function of avifil32.dll, or NULL.
 */
static void *nb_avi_fn(const char *name)
{
    return (void *)nb_proc("avifil32.dll", name);
}

/*
 * Makes a writer. codec is a four-character code, or NULL.
 */
nb_avi_writer::nb_avi_writer(const char *codec)
    : fourcc(0), file(NULL), raw(NULL), stream(NULL), count(0), started(FALSE)
{
    memset(&bih, 0, sizeof bih);
    if (codec != NULL && strlen(codec) == 4)
        fourcc = mmioFOURCC(codec[0], codec[1], codec[2], codec[3]);
}

/*
 * Makes the AVI file with one video stream. Returns NO_ERROR, or an
 * error code.
 */
DWORD nb_avi_writer::open(const char *path, int w, int h, int fps)
{
    nb_avi_init_fn init = (nb_avi_init_fn)nb_avi_fn("AVIFileInit");
    nb_avi_open_fn open_fn = (nb_avi_open_fn)nb_avi_fn("AVIFileOpenA");
    nb_avi_create_fn create = (nb_avi_create_fn)nb_avi_fn("AVIFileCreateStreamA");
    nb_avi_format_fn format = (nb_avi_format_fn)nb_avi_fn("AVIStreamSetFormat");
    AVISTREAMINFOA info;

    if (init == NULL || open_fn == NULL || create == NULL || format == NULL)
        return ERROR_PROC_NOT_FOUND;
    init();
    started = TRUE;
    DeleteFileA(path); /* AVIFileOpen adds to a file that exists. */
    if (open_fn((PAVIFILE *)&file, path, OF_WRITE | OF_CREATE, NULL) != S_OK)
        return ERROR_CANNOT_MAKE;
    bih.biSize = sizeof bih;
    bih.biWidth = w;
    bih.biHeight = h;
    bih.biPlanes = 1;
    bih.biBitCount = 24;
    bih.biCompression = BI_RGB;
    bih.biSizeImage = (DWORD)(((w * 3 + 3) & ~3) * h);
    memset(&info, 0, sizeof info);
    info.fccType = streamtypeVIDEO;
    info.dwScale = 1;
    info.dwRate = (DWORD)fps;
    info.dwSuggestedBufferSize = bih.biSizeImage;
    SetRect(&info.rcFrame, 0, 0, w, h);
    if (create((PAVIFILE)file, (PAVISTREAM *)&raw, &info) != S_OK)
        return ERROR_CANNOT_MAKE;
    stream = raw;
    if (fourcc != 0) {
        nb_avi_compress_fn compress = (nb_avi_compress_fn)nb_avi_fn("AVIMakeCompressedStream");
        AVICOMPRESSOPTIONS opts;
        memset(&opts, 0, sizeof opts);
        opts.fccType = streamtypeVIDEO;
        opts.fccHandler = fourcc;
        opts.dwQuality = 7500;
        if (compress == NULL || compress((PAVISTREAM *)&stream, (PAVISTREAM)raw, &opts, NULL) != S_OK) {
            stream = NULL;
            return ERROR_BAD_FORMAT;
        }
    }
    if (format((PAVISTREAM)stream, 0, &bih, sizeof bih) != S_OK)
        return ERROR_BAD_FORMAT;
    return NO_ERROR;
}

/*
 * Adds one frame as a key frame. Returns FALSE on failure.
 */
BOOL nb_avi_writer::add(const BYTE *bits)
{
    nb_avi_write_fn write = (nb_avi_write_fn)nb_avi_fn("AVIStreamWrite");

    if (write == NULL || stream == NULL)
        return FALSE;
    if (write((PAVISTREAM)stream, count, 1, (LPVOID)bits, (LONG)bih.biSizeImage, AVIIF_KEYFRAME, NULL, NULL) !=
        S_OK)
        return FALSE;
    count++;
    return TRUE;
}

/*
 * Releases the streams and the file. AVIFileRelease writes the index.
 */
void nb_avi_writer::close(void)
{
    nb_avi_release_fn stream_release = (nb_avi_release_fn)nb_avi_fn("AVIStreamRelease");
    nb_avi_release_fn file_release = (nb_avi_release_fn)nb_avi_fn("AVIFileRelease");
    nb_avi_init_fn done = (nb_avi_init_fn)nb_avi_fn("AVIFileExit");

    if (stream != NULL && stream != raw)
        stream_release(stream);
    if (raw != NULL)
        stream_release(raw);
    if (file != NULL)
        file_release(file);
    if (started)
        done();
    stream = raw = file = NULL;
    started = FALSE;
}

/*
 * Makes a writer.
 */
nb_gif_writer::nb_gif_writer() : file(INVALID_HANDLE_VALUE), index(NULL), delay(10)
{
}

/*
 * Sends bytes to the file. The sink of nbgif.
 */
int nb_gif_writer::sink(void *ctx, const unsigned char *data, size_t len)
{
    DWORD done;

    return WriteFile((HANDLE)ctx, data, (DWORD)len, &done, NULL) && done == len;
}

/*
 * Makes the GIF file and writes its header. Returns NO_ERROR, or an
 * error code.
 */
DWORD nb_gif_writer::open(const char *path, int w, int h, int fps)
{
    if (w > 65535 || h > 65535)
        return ERROR_INVALID_PARAMETER;
    index = (unsigned char *)nb_alloc((size_t)w * h);
    if (index == NULL)
        return ERROR_NOT_ENOUGH_MEMORY;
    file = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE)
        return GetLastError();
    delay = fps > 0 ? (100 + fps / 2) / fps : 10;
    return nb_gif_begin(&gif, w, h, sink, file) ? NO_ERROR : ERROR_WRITE_FAULT;
}

/*
 * Changes the DIB to palette indexes, rows from the top, and adds the
 * frame. Returns FALSE on failure.
 */
BOOL nb_gif_writer::add(const BYTE *bits)
{
    int stride = (gif.w * 3 + 3) & ~3, x, y;

    for (y = 0; y < gif.h; y++) {
        const BYTE *src = bits + (size_t)(gif.h - 1 - y) * stride;
        unsigned char *dst = index + (size_t)y * gif.w;
        for (x = 0; x < gif.w; x++, src += 3)
            dst[x] = nb_gif_index(src[0], src[1], src[2]);
    }
    return nb_gif_frame(&gif, index, delay);
}

/*
 * Writes the end of the GIF file and closes it.
 */
void nb_gif_writer::close(void)
{
    if (file != INVALID_HANDLE_VALUE) {
        nb_gif_end(&gif);
        CloseHandle(file);
        file = INVALID_HANDLE_VALUE;
    }
    nb_free(index);
    index = NULL;
}

/*
 * Selects a writer for a file name: ".gif" gives gif, other names
 * give avi.
 */
nb_frame_writer *nb_record_writer_for(const char *path, nb_avi_writer *avi, nb_gif_writer *gif)
{
    size_t n = strlen(path);

    if (n > 4 && lstrcmpiA(path + n - 4, ".gif") == 0)
        return gif;
    return avi;
}

/*
 * Makes an empty recorder.
 */
nb_recorder::nb_recorder() : out(NULL), rate(10), mem(NULL), dib(NULL), old(NULL), bits(NULL), count(0)
{
    SetRectEmpty(&rect);
}

/*
 * Releases the memory of the recorder.
 */
nb_recorder::~nb_recorder()
{
    stop();
}

/*
 * Opens the writer on path for the screen rectangle area. The DIB
 * section has the format that the writers get. Returns NO_ERROR, or
 * an error code.
 */
DWORD nb_recorder::start(nb_frame_writer *writer, const char *path, const RECT *area, int fps)
{
    BITMAPINFO bi;
    int w = area->right - area->left, h = area->bottom - area->top;
    DWORD err;

    if (w <= 0 || h <= 0 || fps <= 0)
        return ERROR_INVALID_PARAMETER;
    memset(&bi, 0, sizeof bi);
    bi.bmiHeader.biSize = sizeof bi.bmiHeader;
    bi.bmiHeader.biWidth = w;
    bi.bmiHeader.biHeight = h;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 24;
    bi.bmiHeader.biCompression = BI_RGB;
    mem = CreateCompatibleDC(NULL);
    dib = CreateDIBSection(mem, &bi, DIB_RGB_COLORS, (void **)&bits, NULL, 0);
    if (mem == NULL || dib == NULL) {
        stop();
        return ERROR_NOT_ENOUGH_MEMORY;
    }
    old = (HBITMAP)SelectObject(mem, dib);
    err = writer->open(path, w, h, fps);
    if (err != NO_ERROR) {
        writer->close();
        stop();
        return err;
    }
    out = writer;
    rect = *area;
    rate = fps;
    count = 0;
    return NO_ERROR;
}

/*
 * Copies the screen, with the mouse pointer, and adds one frame.
 * Returns FALSE on failure.
 */
BOOL nb_recorder::frame(void)
{
    HDC screen;
    CURSORINFO ci;
    BOOL (WINAPI *cursor_fn)(CURSORINFO *) = (BOOL(WINAPI *)(CURSORINFO *))(void *)nb_proc("user32.dll", "GetCursorInfo");

    if (out == NULL)
        return FALSE;
    screen = GetDC(NULL);
    BitBlt(mem, 0, 0, rect.right - rect.left, rect.bottom - rect.top, screen, rect.left, rect.top, SRCCOPY);
    ReleaseDC(NULL, screen);
    /* GetCursorInfo: Windows 98 and 2000 and later. */
    ci.cbSize = sizeof ci;
    if (cursor_fn != NULL && cursor_fn(&ci) && (ci.flags & CURSOR_SHOWING))
        DrawIconEx(mem, ci.ptScreenPos.x - rect.left, ci.ptScreenPos.y - rect.top, ci.hCursor, 0, 0, 0, NULL,
                   DI_NORMAL | DI_COMPAT);
    GdiFlush();
    if (!out->add(bits))
        return FALSE;
    count++;
    return TRUE;
}

/*
 * Closes the file and releases the DIB section.
 */
void nb_recorder::stop(void)
{
    if (out != NULL) {
        out->close();
        out = NULL;
    }
    if (mem != NULL) {
        if (old != NULL)
            SelectObject(mem, old);
        DeleteDC(mem);
    }
    if (dib != NULL)
        DeleteObject(dib);
    mem = NULL;
    dib = old = NULL;
    bits = NULL;
}

/*
 * Records until the time ends (ms, 0 for no limit), the ESC key, or a
 * WM_QUIT message. Frames that are late are not added, so that the
 * file plays at the real speed. Returns FALSE if a frame failed.
 */
BOOL nb_recorder::run(unsigned long ms)
{
    DWORD begin = GetTickCount();
    long due = 0;

    GetAsyncKeyState(VK_ESCAPE); /* Clear the "pushed since the last call" bit. */
    for (;;) {
        DWORD now = GetTickCount() - begin;
        MSG msg;
        while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) {
                PostQuitMessage((int)msg.wParam);
                return TRUE;
            }
            TranslateMessage(&msg);
            DispatchMessageA(&msg);
        }
        if ((ms != 0 && now >= ms) || (GetAsyncKeyState(VK_ESCAPE) & 0x8000))
            return TRUE;
        if ((long)MulDiv((int)now, rate, 1000) >= due) {
            if (!frame())
                return FALSE;
            due = MulDiv((int)now, rate, 1000) + 1;
        } else {
            Sleep(5);
        }
    }
}
