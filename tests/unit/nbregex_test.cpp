// SPDX-License-Identifier: GPL-3.0-or-later
//
// nbregex_test.cpp - Unit tests for src/lib/nbregex.cpp: syntax,
// groups, replacement, case, literal patterns and the loop guards.

#include <windows.h>

#include <gtest/gtest.h>

#include <string>

#include "lib/nbregex.h"

namespace {

/*
 * Replaces the matches of pattern in text and returns the result, or
 * "<error>" if the pattern does not compile or the replace fails.
 */
std::string Replace(const char *pattern, unsigned flags, const char *text, const char *rep,
                    bool all)
{
    const char *error = nullptr;
    nb_regex *re = nb_regex_compile(pattern, flags, &error);
    if (re == nullptr)
        return "<error>";
    char out[512];
    int n = nb_regex_replace(re, text, rep, all ? TRUE : FALSE, out, sizeof out);
    nb_regex_free(re);
    return n < 0 ? "<error>" : out;
}

} // namespace

// Literal text, the first match and all matches.
TEST(NbRegex, Basic)
{
    EXPECT_EQ(Replace("an", 0, "banana", "AN", false), "bANana");
    EXPECT_EQ(Replace("an", 0, "banana", "AN", true), "bANANa");
    EXPECT_EQ(Replace("AN", NB_RE_ICASE, "banana", "x", true), "bxxa");
    EXPECT_EQ(Replace("AN", 0, "banana", "x", true), "banana");
    EXPECT_EQ(Replace("a.c", NB_RE_LITERAL, "abc a.c", "X", true), "abc X");
}

// Groups in the replacement, anchors and counts.
TEST(NbRegex, Groups)
{
    EXPECT_EQ(Replace("(\\w+)\\.(\\w+)$", 0, "photo.jpeg", "$2-$1", false), "jpeg-photo");
    EXPECT_EQ(Replace("^IMG_(\\d{4})(\\d{2})", 0, "IMG_20240105.jpg", "$1-$2", false),
              "2024-0105.jpg");
    EXPECT_EQ(Replace("(a|bc)+", 0, "abcax", "<$0>", false), "<abca>x");
    EXPECT_EQ(Replace("a{2,3}", 0, "aaaaa", "X", true), "XX");
    EXPECT_EQ(Replace("\\$\\$", 0, "a$$", "$$", false), "a$");
}

// Classes, word boundaries, lazy loops and empty matches.
TEST(NbRegex, Classes)
{
    EXPECT_EQ(Replace("[^a-c]+", 0, "abcxyzabc", "-", true), "abc-abc");
    EXPECT_EQ(Replace("[]a]", 0, "]a", "x", true), "xx");
    EXPECT_EQ(Replace("\\bcat\\b", 0, "cat concat cat", "dog", true), "dog concat dog");
    EXPECT_EQ(Replace("a*?b", 0, "aaab", "X", false), "X");
    EXPECT_EQ(Replace("x*", 0, "ab", "-", true), "-a-b-");
    EXPECT_EQ(Replace("\\x41", 0, "zAz", "b", false), "zbz");
}

// A loop whose body matches nothing stops, and a slow pattern stops at
// the step limit.
TEST(NbRegex, Guards)
{
    EXPECT_EQ(Replace("(a*)*", 0, "b", "-", true), "-b-");
    EXPECT_EQ(Replace("(a*)*b", 0, "aaab", "X", false), "X");
    EXPECT_EQ(Replace("(a*)*b", 0, "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaac", "X", false), "<error>");
}

// Patterns that are not valid give an error.
TEST(NbRegex, Errors)
{
    const char *error = nullptr;
    EXPECT_EQ(nb_regex_compile("(a", 0, &error), nullptr);
    EXPECT_NE(error, nullptr);
    EXPECT_EQ(nb_regex_compile("a{3,1}", 0, &error), nullptr);
    EXPECT_EQ(nb_regex_compile("*a", 0, &error), nullptr);
    EXPECT_EQ(nb_regex_compile("[z-a]", 0, &error), nullptr);
}
