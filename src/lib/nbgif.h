/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * nbgif.h - A small GIF encoder for screen recordings. It uses one
 * fixed palette of 6 x 6 x 6 colors, so that each frame needs no
 * color search. The encoder does not use Windows functions, so that
 * the unit tests can run it on all hosts.
 */
#ifndef NB_GIF_H
#define NB_GIF_H

#include <stddef.h>

/* The function that receives the bytes of the GIF file. */
typedef int (*nb_gif_sink)(void *ctx, const unsigned char *data, size_t len);

/* The number of hash slots of the LZW table: a power of two, two
 * times the number of codes. */
#define NB_GIF_HASH 8192

/* The state of one GIF file. */
struct nb_gif {
    nb_gif_sink sink;              /* Receives the bytes. */
    void *ctx;                     /* The first argument of sink. */
    int w, h;                      /* The size of the frames. */
    int failed;                    /* 1 after the sink returned 0. */
    /* The LZW state of the frame that the encoder writes now. */
    long hash_key[NB_GIF_HASH];    /* (prefix << 8 | pixel) + 1, or 0. */
    short hash_code[NB_GIF_HASH];  /* The code of the key. */
    int next_code;                 /* The next free code. */
    int bits;                      /* The code size now. */
    unsigned long acc;             /* The bits that wait for output. */
    int acc_bits;                  /* The number of bits in acc. */
    unsigned char block[256];      /* The data sub-block that fills now. */
};

/*
 * Writes the header, the fixed palette and the loop extension.
 * Returns 0 if the sink failed.
 */
int nb_gif_begin(struct nb_gif *g, int w, int h, nb_gif_sink sink, void *ctx);

/*
 * Changes one 24-bit pixel (blue, green, red) to its palette index.
 */
unsigned char nb_gif_index(unsigned char b, unsigned char g, unsigned char r);

/*
 * Writes one frame of palette indexes (w x h, rows from the top).
 * delay is the time of the frame in 1/100 seconds. Returns 0 if the
 * sink failed.
 */
int nb_gif_frame(struct nb_gif *g, const unsigned char *pixels, int delay);

/*
 * Writes the end of the file. Returns 0 if the sink failed.
 */
int nb_gif_end(struct nb_gif *g);

#endif
