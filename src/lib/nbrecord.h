/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * nbrecord.h - Screen recording to AVI or GIF files. A writer class
 * keeps one file format; the recorder copies the screen into frames
 * and gives them to a writer.
 */
#ifndef NB_RECORD_H
#define NB_RECORD_H

#include <windows.h>

#include "nbgif.h"

/*
 * The interface of a file writer. A frame is a 24-bit DIB, rows from
 * the bottom, each row a multiple of 4 bytes.
 */
class nb_frame_writer {
public:
    /*
     * Makes the file. Returns NO_ERROR, or an error code.
     */
    virtual DWORD open(const char *path, int w, int h, int fps) = 0;

    /*
     * Adds one frame. Returns FALSE on failure.
     */
    virtual BOOL add(const BYTE *bits) = 0;

    /*
     * Completes and closes the file.
     */
    virtual void close(void) = 0;

protected:
    /*
     * The destructor is not virtual: the writers are stack objects.
     */
    ~nb_frame_writer() {}
};

/*
 * AVI files through Video for Windows (avifil32.dll, Windows 95 and
 * later). The frames have no compression, unless a codec is given by
 * its four-character code (for example "MSVC").
 */
class nb_avi_writer final : public nb_frame_writer {
public:
    /*
     * Makes a writer. codec is a four-character code, or NULL.
     */
    explicit nb_avi_writer(const char *codec);

    DWORD open(const char *path, int w, int h, int fps) override;
    BOOL add(const BYTE *bits) override;
    void close(void) override;

private:
    DWORD fourcc;       /* The codec, or 0. */
    void *file;         /* PAVIFILE. */
    void *raw;          /* PAVISTREAM without compression. */
    void *stream;       /* The stream that gets the frames. */
    BITMAPINFOHEADER bih; /* The format of the frames. */
    LONG count;         /* The number of frames written. */
    BOOL started;       /* AVIFileInit was called. */
};

/* Animated GIF files with a fixed palette, through nbgif. */
class nb_gif_writer final : public nb_frame_writer {
public:
    /*
     * Makes a writer.
     */
    nb_gif_writer();

    DWORD open(const char *path, int w, int h, int fps) override;
    BOOL add(const BYTE *bits) override;
    void close(void) override;

    /*
     * Sends bytes to the file. The sink of nbgif.
     */
    static int sink(void *ctx, const unsigned char *data, size_t len);

private:
    struct nb_gif gif;     /* The encoder state. */
    HANDLE file;           /* The output file. */
    unsigned char *index;  /* The palette indexes of one frame. */
    int delay;             /* The frame time in 1/100 seconds. */
};

/*
 * Selects a writer for a file name: ".gif" gives gif, other names
 * give avi.
 */
nb_frame_writer *nb_record_writer_for(const char *path, nb_avi_writer *avi, nb_gif_writer *gif);

/* Copies a part of the screen into a writer at a fixed rate. */
class nb_recorder {
public:
    /*
     * Makes an empty recorder.
     */
    nb_recorder();

    /*
     * Releases the memory of the recorder. Call stop() first.
     */
    ~nb_recorder();

    /*
     * Opens the writer on path for the screen rectangle area. Returns
     * NO_ERROR, or an error code.
     */
    DWORD start(nb_frame_writer *writer, const char *path, const RECT *area, int fps);

    /*
     * Copies the screen and adds one frame. Returns FALSE on failure.
     */
    BOOL frame(void);

    /*
     * Closes the file.
     */
    void stop(void);

    /*
     * Returns the number of frames written.
     */
    long frames(void) const { return count; }

    /*
     * Records until the time ends (ms, 0 for no limit), the ESC key, or
     * a WM_QUIT message. Returns FALSE if a frame failed.
     */
    BOOL run(unsigned long ms);

private:
    nb_frame_writer *out; /* The writer, or NULL. */
    RECT rect;            /* The screen part. */
    int rate;             /* Frames each second. */
    HDC mem;              /* The memory DC of the DIB section. */
    HBITMAP dib, old;     /* The DIB section and the first bitmap of mem. */
    BYTE *bits;           /* The pixels of the DIB section. */
    long count;           /* The number of frames written. */
};

#endif
