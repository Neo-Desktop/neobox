/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * nbimage.h - Picture files: GDI+ when Windows has it (XP and later,
 * or its redistributable), else LoadImage for BMP and OleLoadPicture
 * for JPEG and GIF. All functions operate on Windows 95.
 */
#ifndef NB_IMAGE_H
#define NB_IMAGE_H

#include <windows.h>

/* The GDI+ flat API functions that neobox uses. */
struct nb_gdip {
    ULONG_PTR token; /* The GdiplusStartup token. */
    /* GdiplusShutdown. */
    void(WINAPI *shutdown)(ULONG_PTR);
    /* GdipCreateBitmapFromFile. */
    int(WINAPI *from_file)(const WCHAR *, void **);
    /* GdipCreateHBITMAPFromBitmap. */
    int(WINAPI *to_hbitmap)(void *, HBITMAP *, DWORD);
    /* GdipCreateBitmapFromScan0. */
    int(WINAPI *from_scan0)(int, int, int, int, BYTE *, void **);
    /* GdipSaveImageToFile. */
    int(WINAPI *save)(void *, const WCHAR *, const CLSID *, const void *);
    /* GdipDisposeImage. */
    int(WINAPI *dispose)(void *);
    /* GdipGetImageRawFormat. */
    int(WINAPI *format)(void *, GUID *);
};

/*
 * Starts GDI+ if Windows has it. Returns TRUE if it is available.
 * More calls do nothing.
 */
BOOL nb_gdip_start(void);

/*
 * Stops GDI+ after nb_gdip_start.
 */
void nb_gdip_stop(void);

/*
 * Returns the GDI+ functions, or NULL if GDI+ did not start.
 */
const struct nb_gdip *nb_gdip(void);

/*
 * Converts an ANSI path into UTF-16 (MAX_PATH characters) for GDI+.
 */
void nb_wide_path(const char *path, WCHAR *out);

/*
 * Reads a picture file into a new bitmap. Uses GDI+ if nb_gdip_start
 * started it. *format gets Data1 of the GDI+ raw format GUID, or 0
 * without GDI+. Returns NULL if neobox cannot read the file.
 */
HBITMAP nb_image_load(const char *path, DWORD *format);

#endif
