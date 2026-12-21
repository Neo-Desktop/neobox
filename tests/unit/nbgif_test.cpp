// SPDX-License-Identifier: GPL-3.0-or-later
//
// nbgif_test.cpp - Unit tests for the GIF encoder of src/lib/nbgif.cpp.
// A small LZW decoder in this file reads the encoder output back, so
// that each test compares the pixels with the input. A benchmark
// measures the encoder on a 1280 x 720 frame.

#include <windows.h>

#include <gtest/gtest.h>

#include <stdlib.h>

#include <string>
#include <vector>

#include "lib/nbgif.h"

namespace {

/*
 * The sink of the tests: adds the bytes to a std::string.
 */
int Collect(void *ctx, const unsigned char *data, size_t len)
{
    static_cast<std::string *>(ctx)->append(reinterpret_cast<const char *>(data), len);
    return 1;
}

/*
 * Decodes the LZW data of one image of a GIF at offset pos (the
 * minimum code size byte). Returns the pixels, and moves pos past the
 * block terminator.
 */
std::vector<unsigned char> DecodeImage(const std::string &f, size_t &pos)
{
    int min_bits = (unsigned char)f[pos++];
    std::string data;
    while ((unsigned char)f[pos] != 0) {
        size_t n = (unsigned char)f[pos];
        data.append(f, pos + 1, n);
        pos += n + 1;
    }
    pos++;
    int clear = 1 << min_bits, eoi = clear + 1, bits = min_bits + 1, next = eoi + 1;
    std::vector<std::vector<unsigned char>> table(4096);
    std::vector<unsigned char> out;
    int prev = -1;
    unsigned long acc = 0;
    int nacc = 0;
    size_t i = 0;
    for (;;) {
        while (nacc < bits && i < data.size()) {
            acc |= (unsigned long)(unsigned char)data[i++] << nacc;
            nacc += 8;
        }
        if (nacc < bits)
            break;
        int code = (int)(acc & ((1UL << bits) - 1));
        acc >>= bits;
        nacc -= bits;
        if (code == clear) {
            bits = min_bits + 1;
            next = eoi + 1;
            prev = -1;
            for (int c = 0; c < clear; c++)
                table[c].assign(1, (unsigned char)c);
            continue;
        }
        if (code == eoi)
            break;
        std::vector<unsigned char> entry;
        if (code < next)
            entry = table[code];
        else {
            entry = table[prev];
            entry.push_back(table[prev][0]);
        }
        out.insert(out.end(), entry.begin(), entry.end());
        if (prev >= 0 && next < 4096) {
            table[next] = table[prev];
            table[next].push_back(entry[0]);
            next++;
            if (next == (1 << bits) && bits < 12)
                bits++;
        }
        prev = code;
    }
    return out;
}

/*
 * Encodes frames of w x h pixels and decodes them again. Returns the
 * decoded frames.
 */
std::vector<std::vector<unsigned char>> RoundTrip(int w, int h, const std::vector<std::vector<unsigned char>> &frames)
{
    static nb_gif g;
    std::string file;
    EXPECT_TRUE(nb_gif_begin(&g, w, h, Collect, &file));
    for (const auto &px : frames)
        EXPECT_TRUE(nb_gif_frame(&g, px.data(), 10));
    EXPECT_TRUE(nb_gif_end(&g));

    std::vector<std::vector<unsigned char>> out;
    EXPECT_EQ(file.compare(0, 6, "GIF89a"), 0);
    size_t pos = 13 + 256 * 3 + 19; // Header, palette, loop extension.
    while (pos < file.size() && file[pos] != ';') {
        if (file[pos] == 0x21) {
            pos += 2 + 1 + (unsigned char)file[pos + 2] + 1; // Graphic control.
        } else {
            EXPECT_EQ(file[pos], 0x2c);
            pos += 10;
            out.push_back(DecodeImage(file, pos));
        }
    }
    EXPECT_EQ(file.back(), ';');
    return out;
}

} // namespace

/* Each palette channel goes to the nearest of the 6 levels. */
TEST(NbGif, PaletteIndex)
{
    EXPECT_EQ(nb_gif_index(0, 0, 0), 0);
    EXPECT_EQ(nb_gif_index(255, 255, 255), 215);
    EXPECT_EQ(nb_gif_index(0, 0, 255), 180); // Red is the most significant.
    EXPECT_EQ(nb_gif_index(255, 0, 0), 5);   // Blue is the least.
    EXPECT_EQ(nb_gif_index(25, 26, 0), 6);   // 25 rounds down, 26 rounds up.
}

/* Random, flat and small frames come back the same. */
TEST(NbGif, RoundTrip)
{
    srand(7);
    std::vector<unsigned char> noise(97 * 61), flat(97 * 61, 42), tiny(1, 9);
    for (auto &p : noise)
        p = (unsigned char)(rand() % 216);
    auto got = RoundTrip(97, 61, {noise, flat});
    ASSERT_EQ(got.size(), 2u);
    EXPECT_EQ(got[0], noise);
    EXPECT_EQ(got[1], flat);
    auto one = RoundTrip(1, 1, {tiny});
    ASSERT_EQ(one.size(), 1u);
    EXPECT_EQ(one[0], tiny);
}

/* Large random frames fill the code table and make the encoder clear it. */
TEST(NbGif, TableReset)
{
    srand(11);
    std::vector<unsigned char> noise(400 * 300);
    for (auto &p : noise)
        p = (unsigned char)(rand() % 216);
    auto got = RoundTrip(400, 300, {noise});
    ASSERT_EQ(got.size(), 1u);
    EXPECT_EQ(got[0], noise);
}

/* Benchmark: one 1280 x 720 frame that looks like a desktop. */
TEST(NbGif, EncodeSpeed)
{
    const int w = 1280, h = 720, n = 5;
    std::vector<unsigned char> px((size_t)w * h);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++)
            px[(size_t)y * w + x] = ((x / 8) % 7 == 0 && (y / 14) % 3 != 2) ? 0 : (y < 40 ? 77 : 172);
    static nb_gif g;
    std::string file;
    nb_gif_begin(&g, w, h, Collect, &file);
    // The retro C runtime has no clock(): use the performance counter.
    LARGE_INTEGER f, t0, t1;
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&t0);
    for (int i = 0; i < n; i++)
        nb_gif_frame(&g, px.data(), 10);
    QueryPerformanceCounter(&t1);
    double ms = (double)(t1.QuadPart - t0.QuadPart) * 1000.0 / (double)f.QuadPart / n;
    printf("nb_gif_frame: %.2f ms for a 1280x720 frame, %u bytes\n", ms, (unsigned)(file.size() / n));
    EXPECT_LT(ms, 200.0);
}
