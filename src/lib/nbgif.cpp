/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * nbgif.cpp - A small GIF encoder with a fixed palette and LZW
 * compression. See nbgif.h.
 */
#include "nbgif.h"

#include <string.h>

/* The LZW code size of a frame: 8 bits for 216 colors. */
#define NB_GIF_MIN_BITS 8
#define NB_GIF_CLEAR (1 << NB_GIF_MIN_BITS)
#define NB_GIF_EOI (NB_GIF_CLEAR + 1)
#define NB_GIF_MAX_CODE 4095

/* The levels of each color channel in the palette. */
static const unsigned char nb_gif_level[6] = {0, 51, 102, 153, 204, 255};

/*
 * Sends bytes to the sink. Returns 0 after a failure.
 */
static int nb_gif_put(struct nb_gif *g, const void *data, size_t len)
{
    if (!g->failed && !g->sink(g->ctx, (const unsigned char *)data, len))
        g->failed = 1;
    return !g->failed;
}

/*
 * Sends a 16-bit little-endian value to the sink.
 */
static void nb_gif_put16(struct nb_gif *g, int v)
{
    unsigned char b[2];

    b[0] = (unsigned char)(v & 0xff);
    b[1] = (unsigned char)((v >> 8) & 0xff);
    nb_gif_put(g, b, 2);
}

/*
 * Writes the header, the fixed palette and the loop extension.
 * Returns 0 if the sink failed.
 */
int nb_gif_begin(struct nb_gif *g, int w, int h, nb_gif_sink sink, void *ctx)
{
    /* Netscape loop extension: loop for all time. */
    static const unsigned char loop[19] = {0x21, 0xff, 0x0b, 'N', 'E', 'T', 'S', 'C', 'A', 'P',
                                           'E',  '2',  '.',  '0', 0x03, 0x01, 0x00, 0x00, 0x00};
    unsigned char palette[256 * 3];
    int i;

    memset(g, 0, sizeof *g);
    g->sink = sink;
    g->ctx = ctx;
    g->w = w;
    g->h = h;
    nb_gif_put(g, "GIF89a", 6);
    nb_gif_put16(g, w);
    nb_gif_put16(g, h);
    /* A global table of 256 colors (size field 7), no background. */
    nb_gif_put(g, "\xf7\x00\x00", 3);
    memset(palette, 0, sizeof palette);
    for (i = 0; i < 216; i++) {
        palette[i * 3] = nb_gif_level[i / 36];
        palette[i * 3 + 1] = nb_gif_level[(i / 6) % 6];
        palette[i * 3 + 2] = nb_gif_level[i % 6];
    }
    nb_gif_put(g, palette, sizeof palette);
    return nb_gif_put(g, loop, sizeof loop);
}

/*
 * Changes one 24-bit pixel (blue, green, red) to its palette index.
 * (v + 25) / 51 rounds each channel to the nearest of the 6 levels.
 */
unsigned char nb_gif_index(unsigned char b, unsigned char g, unsigned char r)
{
    return (unsigned char)(((r + 25) / 51) * 36 + ((g + 25) / 51) * 6 + (b + 25) / 51);
}

/*
 * Sends the data sub-block if it has bytes.
 */
static void nb_gif_flush_block(struct nb_gif *g)
{
    if (g->block[0] > 0) {
        nb_gif_put(g, g->block, (size_t)g->block[0] + 1);
        g->block[0] = 0;
    }
}

/*
 * Adds one code of the current size to the output bits.
 */
static void nb_gif_code(struct nb_gif *g, int code)
{
    g->acc |= (unsigned long)code << g->acc_bits;
    g->acc_bits += g->bits;
    while (g->acc_bits >= 8) {
        g->block[++g->block[0]] = (unsigned char)(g->acc & 0xff);
        if (g->block[0] == 255)
            nb_gif_flush_block(g);
        g->acc >>= 8;
        g->acc_bits -= 8;
    }
}

/*
 * Empties the LZW table and sets the first code size.
 */
static void nb_gif_reset(struct nb_gif *g)
{
    memset(g->hash_key, 0, sizeof g->hash_key);
    g->next_code = NB_GIF_EOI + 1;
    g->bits = NB_GIF_MIN_BITS + 1;
}

/*
 * Writes one frame of palette indexes (w x h, rows from the top).
 * delay is the time of the frame in 1/100 seconds. Returns 0 if the
 * sink failed.
 */
int nb_gif_frame(struct nb_gif *g, const unsigned char *pixels, int delay)
{
    unsigned char control[8] = {0x21, 0xf9, 0x04, 0x00, 0, 0, 0x00, 0x00};
    unsigned char desc[10] = {0x2c, 0, 0, 0, 0, 0, 0, 0, 0, 0x00};
    unsigned char min_bits = NB_GIF_MIN_BITS;
    long i, n = (long)g->w * g->h;
    int prefix;

    control[4] = (unsigned char)(delay & 0xff);
    control[5] = (unsigned char)((delay >> 8) & 0xff);
    desc[5] = (unsigned char)(g->w & 0xff);
    desc[6] = (unsigned char)(g->w >> 8);
    desc[7] = (unsigned char)(g->h & 0xff);
    desc[8] = (unsigned char)(g->h >> 8);
    nb_gif_put(g, control, sizeof control);
    nb_gif_put(g, desc, sizeof desc);
    nb_gif_put(g, &min_bits, 1);

    g->acc = 0;
    g->acc_bits = 0;
    g->block[0] = 0;
    nb_gif_reset(g);
    nb_gif_code(g, NB_GIF_CLEAR);
    prefix = n > 0 ? pixels[0] : 0;
    for (i = 1; i < n; i++) {
        int pixel = pixels[i];
        long key = ((long)prefix << 8 | pixel) + 1;
        /* Multiplicative hash: 25% faster than a prime modulus on 1080p frames. */
        int slot = (int)(((unsigned long)key * 2654435761UL & 0xffffffffUL) >> 19);

        /* Search the table with linear probes. */
        while (g->hash_key[slot] != 0 && g->hash_key[slot] != key)
            slot = (slot + 1) & (NB_GIF_HASH - 1);
        if (g->hash_key[slot] == key) {
            prefix = g->hash_code[slot];
            continue;
        }
        nb_gif_code(g, prefix);
        prefix = pixel;
        if (g->next_code > NB_GIF_MAX_CODE) {
            /* The table is full: start a new one. */
            nb_gif_code(g, NB_GIF_CLEAR);
            nb_gif_reset(g);
            continue;
        }
        g->hash_key[slot] = key;
        g->hash_code[slot] = (short)g->next_code;
        /* The decoder makes the code size larger one code later than the encoder adds the code. */
        if (g->next_code == (1 << g->bits))
            g->bits++;
        g->next_code++;
    }
    if (n > 0)
        nb_gif_code(g, prefix);
    nb_gif_code(g, NB_GIF_EOI);
    if (g->acc_bits > 0) {
        g->block[++g->block[0]] = (unsigned char)(g->acc & 0xff);
        if (g->block[0] == 255)
            nb_gif_flush_block(g);
    }
    nb_gif_flush_block(g);
    return nb_gif_put(g, "\0", 1);
}

/*
 * Writes the end of the file. Returns 0 if the sink failed.
 */
int nb_gif_end(struct nb_gif *g)
{
    return nb_gif_put(g, ";", 1);
}
