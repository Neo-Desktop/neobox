// SPDX-License-Identifier: GPL-3.0-or-later
//
// nbhash_test.cpp - Unit tests for src/lib/nbhash.cpp with the test
// vectors of RFC 1321 and FIPS 180-4.

#include <gtest/gtest.h>

#include <algorithm>
#include <cstring>
#include <string>

#include "lib/nbhash.h"

namespace {

/* The three digests of one input, as hexadecimal text. */
struct Hex {
    std::string md5;    // MD5 digest.
    std::string sha1;   // SHA-1 digest.
    std::string sha256; // SHA-256 digest.
};

/*
 * Hashes data in pieces of chunk bytes and returns the digests as text.
 */
Hex HashPieces(const std::string &data, size_t chunk)
{
    struct nb_hash h;
    struct nb_digest d;
    nb_hash_init(&h);
    for (size_t pos = 0; pos < data.size(); pos += chunk)
        nb_hash_update(&h, data.data() + pos, std::min(chunk, data.size() - pos));
    nb_hash_final(&h, &d);
    char buf[65];
    Hex out;
    nb_hex(d.md5, 16, buf);
    out.md5 = buf;
    nb_hex(d.sha1, 20, buf);
    out.sha1 = buf;
    nb_hex(d.sha256, 32, buf);
    out.sha256 = buf;
    return out;
}

} // namespace

// The empty input gives the known digests.
TEST(Hash, Empty)
{
    Hex h = HashPieces("", 1);
    EXPECT_EQ(h.md5, "d41d8cd98f00b204e9800998ecf8427e");
    EXPECT_EQ(h.sha1, "da39a3ee5e6b4b0d3255bfef95601890afd80709");
    EXPECT_EQ(h.sha256, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
}

// "abc" gives the known digests.
TEST(Hash, Abc)
{
    Hex h = HashPieces("abc", 64);
    EXPECT_EQ(h.md5, "900150983cd24fb0d6963f7d28e17f72");
    EXPECT_EQ(h.sha1, "a9993e364706816aba3e25717850c26c9cd0d89d");
    EXPECT_EQ(h.sha256, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
}

// A 56-byte input needs a second padding block.
TEST(Hash, TwoPaddingBlocks)
{
    Hex h = HashPieces("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq", 7);
    EXPECT_EQ(h.md5, "8215ef0796a20bcaaae116d3876c664a");
    EXPECT_EQ(h.sha1, "84983e441c3bd26ebaae4aa1f95129e5e54670f1");
    EXPECT_EQ(h.sha256, "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
}

// One million "a" characters, in pieces that do not align with blocks.
TEST(Hash, MillionA)
{
    Hex h = HashPieces(std::string(1000000, 'a'), 997);
    EXPECT_EQ(h.md5, "7707d6ae4e027c70eea2a935c2296f21");
    EXPECT_EQ(h.sha1, "34aa973cd4c4daa4f61eeb2bdbad27316534016f");
    EXPECT_EQ(h.sha256, "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
}

// The result does not change with the size of the pieces.
TEST(Hash, PieceSizeDoesNotMatter)
{
    std::string data;
    for (int i = 0; i < 1000; i++)
        data += static_cast<char>(i * 7);
    Hex a = HashPieces(data, 1);
    Hex b = HashPieces(data, 63);
    Hex c = HashPieces(data, 1000);
    EXPECT_EQ(a.sha256, b.sha256);
    EXPECT_EQ(a.sha256, c.sha256);
    EXPECT_EQ(a.md5, c.md5);
    EXPECT_EQ(a.sha1, c.sha1);
}
