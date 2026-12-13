/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * nbhash.cpp - MD5 (RFC 1321), SHA-1 and SHA-256 (FIPS 180-4).
 *
 * The three functions use the same 64-byte blocks and the same padding,
 * thus one pass over the data computes all three.
 */
#include "nbhash.h"

#include <string.h>

typedef unsigned int u32;

/*
 * Rotates x to the left by n bits.
 */
static inline u32 rol(u32 x, int n)
{
    return (x << n) | (x >> (32 - n));
}

/*
 * Rotates x to the right by n bits.
 */
static inline u32 ror(u32 x, int n)
{
    return (x >> n) | (x << (32 - n));
}

/*
 * Reads a little-endian 32-bit value.
 */
static inline u32 load_le(const unsigned char *p)
{
    return (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24);
}

/*
 * Reads a big-endian 32-bit value.
 */
static inline u32 load_be(const unsigned char *p)
{
    return ((u32)p[0] << 24) | ((u32)p[1] << 16) | ((u32)p[2] << 8) | (u32)p[3];
}

/*
 * Writes a big-endian 32-bit value.
 */
static inline void store_be(unsigned char *p, u32 v)
{
    p[0] = (unsigned char)(v >> 24);
    p[1] = (unsigned char)(v >> 16);
    p[2] = (unsigned char)(v >> 8);
    p[3] = (unsigned char)v;
}

/*
 * Processes one 64-byte block with MD5.
 */
static void md5_block(u32 s[4], const unsigned char *b)
{
    static const u32 k[64] = {
        0xd76aa478, 0xe8c7b756, 0x242070db, 0xc1bdceee, 0xf57c0faf, 0x4787c62a,
        0xa8304613, 0xfd469501, 0x698098d8, 0x8b44f7af, 0xffff5bb1, 0x895cd7be,
        0x6b901122, 0xfd987193, 0xa679438e, 0x49b40821, 0xf61e2562, 0xc040b340,
        0x265e5a51, 0xe9b6c7aa, 0xd62f105d, 0x02441453, 0xd8a1e681, 0xe7d3fbc8,
        0x21e1cde6, 0xc33707d6, 0xf4d50d87, 0x455a14ed, 0xa9e3e905, 0xfcefa3f8,
        0x676f02d9, 0x8d2a4c8a, 0xfffa3942, 0x8771f681, 0x6d9d6122, 0xfde5380c,
        0xa4beea44, 0x4bdecfa9, 0xf6bb4b60, 0xbebfbc70, 0x289b7ec6, 0xeaa127fa,
        0xd4ef3085, 0x04881d05, 0xd9d4d039, 0xe6db99e5, 0x1fa27cf8, 0xc4ac5665,
        0xf4292244, 0x432aff97, 0xab9423a7, 0xfc93a039, 0x655b59c3, 0x8f0ccc92,
        0xffeff47d, 0x85845dd1, 0x6fa87e4f, 0xfe2ce6e0, 0xa3014314, 0x4e0811a1,
        0xf7537e82, 0xbd3af235, 0x2ad7d2bb, 0xeb86d391};
    static const int r[64] = {7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22,
                              5, 9,  14, 20, 5, 9,  14, 20, 5, 9,  14, 20, 5, 9,  14, 20,
                              4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23,
                              6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21};
    u32 m[16], a = s[0], bb = s[1], c = s[2], d = s[3];
    int i;

    for (i = 0; i < 16; i++)
        m[i] = load_le(b + i * 4);
    for (i = 0; i < 64; i++) {
        u32 f;
        int g;
        if (i < 16) {
            f = (bb & c) | (~bb & d);
            g = i;
        } else if (i < 32) {
            f = (d & bb) | (~d & c);
            g = (5 * i + 1) % 16;
        } else if (i < 48) {
            f = bb ^ c ^ d;
            g = (3 * i + 5) % 16;
        } else {
            f = c ^ (bb | ~d);
            g = (7 * i) % 16;
        }
        f = f + a + k[i] + m[g];
        a = d;
        d = c;
        c = bb;
        bb = bb + rol(f, r[i]);
    }
    s[0] += a;
    s[1] += bb;
    s[2] += c;
    s[3] += d;
}

/*
 * Processes one 64-byte block with SHA-1.
 */
static void sha1_block(u32 s[5], const unsigned char *b)
{
    u32 w[80], a = s[0], bb = s[1], c = s[2], d = s[3], e = s[4];
    int i;

    for (i = 0; i < 16; i++)
        w[i] = load_be(b + i * 4);
    for (i = 16; i < 80; i++)
        w[i] = rol(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
    for (i = 0; i < 80; i++) {
        u32 f, k, t;
        if (i < 20) {
            f = (bb & c) | (~bb & d);
            k = 0x5a827999;
        } else if (i < 40) {
            f = bb ^ c ^ d;
            k = 0x6ed9eba1;
        } else if (i < 60) {
            f = (bb & c) | (bb & d) | (c & d);
            k = 0x8f1bbcdc;
        } else {
            f = bb ^ c ^ d;
            k = 0xca62c1d6;
        }
        t = rol(a, 5) + f + e + k + w[i];
        e = d;
        d = c;
        c = rol(bb, 30);
        bb = a;
        a = t;
    }
    s[0] += a;
    s[1] += bb;
    s[2] += c;
    s[3] += d;
    s[4] += e;
}

/*
 * Processes one 64-byte block with SHA-256.
 */
static void sha256_block(u32 s[8], const unsigned char *b)
{
    static const u32 k[64] = {
        0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1,
        0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3,
        0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174, 0xe49b69c1, 0xefbe4786,
        0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
        0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147,
        0x06ca6351, 0x14292967, 0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13,
        0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85, 0xa2bfe8a1, 0xa81a664b,
        0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
        0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a,
        0x5b9cca4f, 0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208,
        0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};
    u32 w[64], v[8];
    int i;

    for (i = 0; i < 16; i++)
        w[i] = load_be(b + i * 4);
    for (i = 16; i < 64; i++) {
        u32 s0 = ror(w[i - 15], 7) ^ ror(w[i - 15], 18) ^ (w[i - 15] >> 3);
        u32 s1 = ror(w[i - 2], 17) ^ ror(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    for (i = 0; i < 8; i++)
        v[i] = s[i];
    for (i = 0; i < 64; i++) {
        u32 s1 = ror(v[4], 6) ^ ror(v[4], 11) ^ ror(v[4], 25);
        u32 ch = (v[4] & v[5]) ^ (~v[4] & v[6]);
        u32 t1 = v[7] + s1 + ch + k[i] + w[i];
        u32 s0 = ror(v[0], 2) ^ ror(v[0], 13) ^ ror(v[0], 22);
        u32 maj = (v[0] & v[1]) ^ (v[0] & v[2]) ^ (v[1] & v[2]);
        u32 t2 = s0 + maj;
        v[7] = v[6];
        v[6] = v[5];
        v[5] = v[4];
        v[4] = v[3] + t1;
        v[3] = v[2];
        v[2] = v[1];
        v[1] = v[0];
        v[0] = t1 + t2;
    }
    for (i = 0; i < 8; i++)
        s[i] += v[i];
}

/*
 * Processes one block with all three functions.
 */
static void hash_block(struct nb_hash *h, const unsigned char *b)
{
    md5_block(h->md5, b);
    sha1_block(h->sha1, b);
    sha256_block(h->sha256, b);
}

/*
 * Sets the state to the start values.
 */
void nb_hash_init(struct nb_hash *h)
{
    static const u32 md5_iv[4] = {0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476};
    static const u32 sha1_iv[5] = {0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476,
                                   0xc3d2e1f0};
    static const u32 sha256_iv[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                                     0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};

    memcpy(h->md5, md5_iv, sizeof md5_iv);
    memcpy(h->sha1, sha1_iv, sizeof sha1_iv);
    memcpy(h->sha256, sha256_iv, sizeof sha256_iv);
    h->used = 0;
    h->length = 0;
}

/*
 * Adds size bytes of data to the hashes.
 */
void nb_hash_update(struct nb_hash *h, const void *data, size_t size)
{
    const unsigned char *p = (const unsigned char *)data;

    h->length += size;
    if (h->used > 0) {
        size_t n = 64 - h->used < size ? 64 - h->used : size;
        memcpy(h->block + h->used, p, n);
        h->used += n;
        p += n;
        size -= n;
        if (h->used < 64)
            return;
        hash_block(h, h->block);
        h->used = 0;
    }
    while (size >= 64) {
        hash_block(h, p);
        p += 64;
        size -= 64;
    }
    memcpy(h->block, p, size);
    h->used = size;
}

/*
 * Ends the hashes and writes the digests into d. The padding is the
 * same for the three functions; only the byte order of the length is
 * different (little-endian for MD5).
 */
void nb_hash_final(struct nb_hash *h, struct nb_digest *d)
{
    unsigned long long bits = h->length * 8ULL;
    unsigned char last[128];
    size_t total = h->used < 56 ? 64 : 128;
    size_t off, i;

    /* Data, the 0x80 byte, zeros; the 8 length bytes come at the end. */
    memset(last, 0, sizeof last);
    memcpy(last, h->block, h->used);
    last[h->used] = 0x80;
    for (off = 0; off < total; off += 64) {
        unsigned char *blk = last + off;
        if (off + 64 < total) {
            hash_block(h, blk);
            continue;
        }
        for (i = 0; i < 8; i++)
            blk[56 + i] = (unsigned char)(bits >> (8 * i)); /* MD5: little-endian. */
        md5_block(h->md5, blk);
        for (i = 0; i < 8; i++)
            blk[56 + i] = (unsigned char)(bits >> (56 - 8 * i)); /* SHA: big-endian. */
        sha1_block(h->sha1, blk);
        sha256_block(h->sha256, blk);
    }
    for (i = 0; i < 4; i++) {
        d->md5[i * 4] = (unsigned char)h->md5[i];
        d->md5[i * 4 + 1] = (unsigned char)(h->md5[i] >> 8);
        d->md5[i * 4 + 2] = (unsigned char)(h->md5[i] >> 16);
        d->md5[i * 4 + 3] = (unsigned char)(h->md5[i] >> 24);
    }
    for (i = 0; i < 5; i++)
        store_be(d->sha1 + i * 4, h->sha1[i]);
    for (i = 0; i < 8; i++)
        store_be(d->sha256 + i * 4, h->sha256[i]);
}

/*
 * Writes size bytes as lowercase hexadecimal text into out.
 */
void nb_hex(const unsigned char *data, size_t size, char *out)
{
    static const char digits[] = "0123456789abcdef";
    size_t i;

    for (i = 0; i < size; i++) {
        out[i * 2] = digits[data[i] >> 4];
        out[i * 2 + 1] = digits[data[i] & 15];
    }
    out[size * 2] = '\0';
}
