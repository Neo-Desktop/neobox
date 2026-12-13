// SPDX-License-Identifier: GPL-3.0-or-later
//
// files_test.cpp - Tests of the file and disk applets of phase 3:
// strings, du, junction, streams, movefile and listdlls.

#include <gtest/gtest.h>

#include <algorithm>
#include <cctype>

#include "runner.h"

using nbtest::Quote;
using nbtest::RunNeobox;

namespace {

/*
 * Test data for "strings": ASCII text at offset 3, and UTF-16 text
 * ("hi-wide") at offset 20.
 */
const char kStringsData[] = "XX\001plain-ascii-text\002h\0i\0-\0w\0i\0d\0e\0\003";

/* Fixture that makes a test directory with the "strings" data file. */
class FilesTest : public ::testing::Test {
protected:
    /*
     * Makes the test directory and the data file.
     */
    void SetUp() override
    {
        dir_ = nbtest::MakeTempDir();
        file_ = dir_ + "strings-test.bin";
        ASSERT_TRUE(nbtest::WriteFileBytes(file_, kStringsData, sizeof kStringsData - 1));
    }

    std::string dir_;  // Test directory, with a final backslash.
    std::string file_; // The "strings" data file.
};

/*
 * Returns the text in lowercase.
 */
std::string Lower(std::string s)
{
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

} // namespace

// "strings" finds ASCII text.
TEST_F(FilesTest, StringsAscii)
{
    NB_REQUIRE_APPLET("strings");
    NB_EXPECT_OUTPUT(RunNeobox("strings " + Quote(file_)), "plain-ascii-text");
}

// "strings -u" finds UTF-16 text and not ASCII text.
TEST_F(FilesTest, StringsUnicodeOnly)
{
    NB_REQUIRE_APPLET("strings");
    auto r = RunNeobox("strings -u " + Quote(file_));
    NB_EXPECT_OUTPUT(r, "hi-wide");
    EXPECT_EQ(r.output.find("plain-ascii-text"), std::string::npos) << r.output;
}

// "strings -a -o" writes the decimal offset of each string.
TEST_F(FilesTest, StringsOffsets)
{
    NB_REQUIRE_APPLET("strings");
    NB_EXPECT_OUTPUT(RunNeobox("strings -a -o " + Quote(file_)), "3: plain-ascii-text");
}

// "strings -n" skips strings that are shorter than the minimum.
TEST_F(FilesTest, StringsMinimumLength)
{
    NB_REQUIRE_APPLET("strings");
    auto r = RunNeobox("strings -n 17 " + Quote(file_));
    EXPECT_EQ(r.code, 0u) << r.output;
    EXPECT_EQ(r.output.find("plain-ascii-text"), std::string::npos) << r.output;
}

// "strings" finds its own usage text in neobox.exe.
TEST_F(FilesTest, StringsInProgram)
{
    NB_REQUIRE_APPLET("strings");
    NB_EXPECT_OUTPUT(RunNeobox("strings -n 8 " + Quote(nbtest::ProgramDir() + "neobox.exe")),
                     "Usage: strings");
}

// "du" counts the file of the test directory.
TEST_F(FilesTest, DuCountsFiles)
{
    NB_REQUIRE_APPLET("du");
    auto r = RunNeobox("du " + Quote(dir_));
    NB_EXPECT_OUTPUT(r, "Size on disk");
    EXPECT_NE(r.output.find("Files:        1"), std::string::npos) << r.output;
    EXPECT_NE(r.output.find("Size:         " + std::to_string(sizeof kStringsData - 1) +
                            " bytes"),
              std::string::npos)
        << r.output;
}

// "du -c" writes CSV.
TEST_F(FilesTest, DuCsv)
{
    NB_REQUIRE_APPLET("du");
    NB_EXPECT_OUTPUT(RunNeobox("du -c -l 1 " + Quote(dir_)), "SizeOnDisk");
}

// "du" on a file fails.
TEST_F(FilesTest, DuRejectsFile)
{
    NB_REQUIRE_APPLET("du");
    auto r = RunNeobox("du " + Quote(file_));
    NB_EXPECT_NO_CRASH(r);
    EXPECT_NE(r.code, 0u) << r.output;
}

// "junction -s" does not crash. Wine does not have all reparse points.
TEST_F(FilesTest, JunctionList)
{
    NB_REQUIRE_APPLET("junction");
    NB_EXPECT_NO_CRASH(RunNeobox("junction -s " + Quote(dir_)));
}

// "streams" does not crash. Wine does not have alternate data streams.
TEST_F(FilesTest, StreamsList)
{
    NB_REQUIRE_APPLET("streams");
    NB_EXPECT_NO_CRASH(RunNeobox("streams " + Quote(dir_)));
}

// "movefile -l" shows the operations that wait, or that there are none.
TEST(Movefile, List)
{
    NB_REQUIRE_APPLET("movefile");
    auto r = RunNeobox("movefile -l");
    EXPECT_EQ(r.code, 0u) << r.output;
    EXPECT_TRUE(r.output.find("next start") != std::string::npos ||
                r.output.find("last change") != std::string::npos)
        << r.output;
}

// "movefile" with one argument shows its usage.
TEST(Movefile, OneArgumentIsAnError)
{
    NB_REQUIRE_APPLET("movefile");
    auto r = RunNeobox("movefile onlyone");
    NB_EXPECT_NO_CRASH(r);
    EXPECT_EQ(r.code, 2u) << r.output;
}

// "listdlls neobox" shows the modules of the listdlls process itself.
TEST(Listdlls, OwnProcess)
{
    NB_REQUIRE_APPLET("listdlls");
    auto r = RunNeobox("listdlls neobox");
    EXPECT_EQ(r.code, 0u) << r.output;
    EXPECT_NE(Lower(r.output).find("kernel32"), std::string::npos) << r.output;
}

// "listdlls" with an unknown process fails.
TEST(Listdlls, UnknownProcessFails)
{
    NB_REQUIRE_APPLET("listdlls");
    auto r = RunNeobox("listdlls no-such-process-neobox");
    NB_EXPECT_NO_CRASH(r);
    EXPECT_NE(r.code, 0u) << r.output;
}
