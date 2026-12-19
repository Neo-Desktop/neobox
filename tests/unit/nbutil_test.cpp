// SPDX-License-Identifier: GPL-3.0-or-later
//
// nbutil_test.cpp - Unit tests for src/lib/nbutil.cpp.

#include <gtest/gtest.h>

#include <cstring>
#include <vector>
#include <string>

#include "lib/nbutil.h"

namespace {

/*
 * Formats v with nb_format_u64() and returns the text.
 */
std::string FormatU64(ULONGLONG v, bool group)
{
    char buf[32];
    nb_format_u64(v, buf, group ? TRUE : FALSE);
    return buf;
}

/*
 * Formats a span of 100 ns units with nb_format_span() and returns the
 * text.
 */
std::string FormatSpan(ULONGLONG t)
{
    char buf[32];
    nb_format_span(t, buf);
    return buf;
}

/* Result of one nb_getopt() call. */
struct Opt {
    int c;           // Return value.
    std::string arg; // Argument, or empty.
};

/*
 * Calls nb_getopt() until it returns -1. Returns the options in order
 * and sets *index to the index of the first operand.
 */
std::vector<Opt> ParseAll(std::vector<const char *> args, const char *spec, int *index)
{
    std::vector<char *> argv;
    for (const char *a : args)
        argv.push_back(const_cast<char *>(a));
    struct nb_getopt st;
    std::memset(&st, 0, sizeof st);
    std::vector<Opt> out;
    int c;
    while ((c = nb_getopt(static_cast<int>(argv.size()), argv.data(), spec, &st)) != -1)
        out.push_back({c, st.arg != nullptr ? st.arg : ""});
    *index = st.index;
    return out;
}

} // namespace

// Zero gives "0".
TEST(FormatU64, Zero) { EXPECT_EQ(FormatU64(0, false), "0"); }

// Values above 32 bits keep all digits.
TEST(FormatU64, LargeValues)
{
    EXPECT_EQ(FormatU64(18446744073709551615ULL, false), "18446744073709551615");
    EXPECT_EQ(FormatU64(4294967296ULL, false), "4294967296");
}

// With groups, a comma separates each three digits.
TEST(FormatU64, Groups)
{
    EXPECT_EQ(FormatU64(999, true), "999");
    EXPECT_EQ(FormatU64(1000, true), "1,000");
    EXPECT_EQ(FormatU64(1234567, true), "1,234,567");
    EXPECT_EQ(FormatU64(18446744073709551615ULL, true), "18,446,744,073,709,551,615");
}

// Decimal text gives its value.
TEST(ParseUlong, AcceptsNumbers)
{
    unsigned long v = 0;
    EXPECT_TRUE(nb_parse_ulong("0", &v));
    EXPECT_EQ(v, 0UL);
    EXPECT_TRUE(nb_parse_ulong("4294967295", &v));
    EXPECT_EQ(v, 4294967295UL);
}

// Empty text, letters and signs are not numbers.
TEST(ParseUlong, RejectsOtherText)
{
    unsigned long v = 0;
    EXPECT_FALSE(nb_parse_ulong("", &v));
    EXPECT_FALSE(nb_parse_ulong("12a", &v));
    EXPECT_FALSE(nb_parse_ulong("-1", &v));
}

// The file name part follows the last backslash or slash.
TEST(BaseName, Paths)
{
    EXPECT_STREQ(nb_base_name("C:\\Windows\\notepad.exe"), "notepad.exe");
    EXPECT_STREQ(nb_base_name("dir/file.txt"), "file.txt");
    EXPECT_STREQ(nb_base_name("plain"), "plain");
}

// A span shows as h:mm:ss.mmm.
TEST(FormatSpan, HoursMinutesSeconds)
{
    EXPECT_EQ(FormatSpan(0), "0:00:00.000");
    // 1 h 2 min 3.456 s in 100 ns units.
    EXPECT_EQ(FormatSpan(37234560000ULL), "1:02:03.456");
}

// The function converts only len characters.
TEST(WideToAnsi, CountedString)
{
    const WCHAR text[] = {'n', 'e', 'o', 'b', 'o', 'x', 'X'};
    char buf[16];
    nb_wide_to_ansi(text, 6, buf, sizeof buf);
    EXPECT_STREQ(buf, "neobox");
}

// The result never writes past the buffer size.
TEST(WideToAnsi, NeverOverflows)
{
    const WCHAR text[] = {'a', 'b', 'c', 'd', 'e', 'f'};
    char buf[8];
    std::memset(buf, 'Z', sizeof buf);
    nb_wide_to_ansi(text, 6, buf, 4);
    EXPECT_LT(std::strlen(buf), 4u);
    EXPECT_EQ(buf[4], 'Z');
}

// "-" and "/" start options; the first operand ends them.
TEST(Getopt, FlagsAndOperands)
{
    int index = 0;
    auto opts = ParseAll({"app", "-a", "/b", "file"}, "ab", &index);
    ASSERT_EQ(opts.size(), 2u);
    EXPECT_EQ(opts[0].c, 'a');
    EXPECT_EQ(opts[1].c, 'b');
    EXPECT_EQ(index, 3);
}

// "-ab" gives two options.
TEST(Getopt, GroupedFlags)
{
    int index = 0;
    auto opts = ParseAll({"app", "-ab"}, "ab", &index);
    ASSERT_EQ(opts.size(), 2u);
    EXPECT_EQ(opts[0].c, 'a');
    EXPECT_EQ(opts[1].c, 'b');
    EXPECT_EQ(index, 2);
}

// An argument follows the letter or is the next word.
TEST(Getopt, Arguments)
{
    int index = 0;
    auto opts = ParseAll({"app", "-n", "5", "-m7", "x"}, "n:m:", &index);
    ASSERT_EQ(opts.size(), 2u);
    EXPECT_EQ(opts[0].c, 'n');
    EXPECT_EQ(opts[0].arg, "5");
    EXPECT_EQ(opts[1].c, 'm');
    EXPECT_EQ(opts[1].arg, "7");
    EXPECT_EQ(index, 4);
}

// A missing argument gives "?".
TEST(Getopt, MissingArgument)
{
    int index = 0;
    auto opts = ParseAll({"app", "-n"}, "n:", &index);
    ASSERT_EQ(opts.size(), 1u);
    EXPECT_EQ(opts[0].c, '?');
}

// An unknown letter gives "?".
TEST(Getopt, UnknownOption)
{
    int index = 0;
    auto opts = ParseAll({"app", "-z"}, "a", &index);
    ASSERT_EQ(opts.size(), 1u);
    EXPECT_EQ(opts[0].c, '?');
}

// Options ignore case, as in PsTools.
TEST(Getopt, IgnoresCase)
{
    int index = 0;
    auto opts = ParseAll({"app", "-A"}, "a", &index);
    ASSERT_EQ(opts.size(), 1u);
    EXPECT_EQ(opts[0].c, 'a');
}

// nb_getopt ignores "-nobanner" and "-accepteula".
TEST(Getopt, IgnoresPsToolsOptions)
{
    int index = 0;
    auto opts = ParseAll({"app", "-nobanner", "/accepteula", "-a"}, "an:", &index);
    ASSERT_EQ(opts.size(), 1u);
    EXPECT_EQ(opts[0].c, 'a');
}

// An argument with a second "/" is a Linux-style path, not an option.
TEST(Getopt, LinuxPathIsOperand)
{
    int index = 0;
    auto opts = ParseAll({"app", "/a", "/dev/sda", "-a"}, "a", &index);
    ASSERT_EQ(opts.size(), 1u);
    EXPECT_EQ(opts[0].c, 'a');
    EXPECT_EQ(index, 2);
}

// "--" ends the options.
TEST(Getopt, DoubleDashEndsOptions)
{
    int index = 0;
    auto opts = ParseAll({"app", "--", "-a"}, "a", &index);
    EXPECT_TRUE(opts.empty());
    EXPECT_EQ(index, 2);
}

// nb_alloc() gives memory set to zero.
TEST(Memory, AllocIsZeroed)
{
    auto *p = static_cast<unsigned char *>(nb_alloc(64));
    ASSERT_NE(p, nullptr);
    for (int i = 0; i < 64; i++)
        EXPECT_EQ(p[i], 0);
    nb_free(p);
}

// nb_realloc() keeps the data, and nb_free(NULL) is correct.
TEST(Memory, ReallocKeepsData)
{
    auto *p = static_cast<char *>(nb_alloc(8));
    ASSERT_NE(p, nullptr);
    std::strcpy(p, "neobox");
    p = static_cast<char *>(nb_realloc(p, 4096));
    ASSERT_NE(p, nullptr);
    EXPECT_STREQ(p, "neobox");
    nb_free(p);
    nb_free(nullptr);
}

// The Windows version has a known platform.
TEST(System, VersionIsKnown)
{
    const struct nb_os *os = nb_os_version();
    ASSERT_NE(os, nullptr);
    EXPECT_GE(os->major, 3u);
    EXPECT_TRUE(os->platform == VER_PLATFORM_WIN32_NT ||
                os->platform == VER_PLATFORM_WIN32_WINDOWS);
}

// The uptime increases.
TEST(System, UptimeIncreases)
{
    ULONGLONG a = nb_uptime_ms();
    Sleep(20);
    EXPECT_GT(nb_uptime_ms(), a);
}

// nb_proc() finds present functions and gives NULL for others.
TEST(System, ProcFindsKernelFunction)
{
    EXPECT_NE(nb_proc("kernel32.dll", "GetVersion"), nullptr);
    EXPECT_EQ(nb_proc("kernel32.dll", "NoSuchFunctionInNeobox"), nullptr);
    EXPECT_EQ(nb_proc("no-such-dll-neobox.dll", "x"), nullptr);
}

// nb_reg_string() reads a value that every Windows has.
TEST(Registry, ReadsAKnownValue)
{
    char buf[MAX_PATH];
    const char *key = nb_os_version()->platform == VER_PLATFORM_WIN32_NT
                          ? "SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion"
                          : "SOFTWARE\\Microsoft\\Windows\\CurrentVersion";
    EXPECT_TRUE(nb_reg_string(HKEY_LOCAL_MACHINE, key, "ProductName", buf, sizeof buf, 0));
    EXPECT_GT(std::strlen(buf), 0u);
    EXPECT_FALSE(nb_reg_string(HKEY_LOCAL_MACHINE, key, "NoSuchNeoboxValue", buf,
                               sizeof buf, 0));
}

namespace {

/*
 * Returns the full path of the loaded kernel32.dll.
 */
std::string Kernel32Path()
{
    char path[MAX_PATH];
    DWORD n = GetModuleFileNameA(GetModuleHandleA("kernel32.dll"), path, sizeof path);
    return std::string(path, n);
}

} // namespace

// nb_version_string() reads the company of kernel32.dll.
TEST(VersionString, ReadsKernel32Company)
{
    char buf[128];
    ASSERT_TRUE(nb_version_string(Kernel32Path().c_str(), "CompanyName", buf, sizeof buf));
    EXPECT_GT(std::strlen(buf), 0u);
}

// nb_version_string() gives FALSE for a key that does not exist.
TEST(VersionString, MissingKey)
{
    char buf[128];
    EXPECT_FALSE(nb_version_string(Kernel32Path().c_str(), "NoSuchNeoboxKey", buf, sizeof buf));
    EXPECT_STREQ(buf, "");
}

// nb_command_image() finds a quoted program with arguments.
TEST(CommandImage, QuotedWithArguments)
{
    std::string k32 = Kernel32Path();
    char out[MAX_PATH];
    std::string cmd = "\"" + k32 + "\" -x \"y z\"";
    EXPECT_TRUE(nb_command_image(cmd.c_str(), out, sizeof out));
    EXPECT_EQ(lstrcmpiA(out, k32.c_str()), 0) << out;
}

// nb_command_image() finds a program in PATH by its name only.
TEST(CommandImage, SearchesPath)
{
    char out[MAX_PATH];
    EXPECT_TRUE(nb_command_image("rundll32.exe shell32.dll,Control_RunDLL", out, sizeof out));
    EXPECT_NE(std::string(out).find("rundll32"), std::string::npos) << out;
}

// nb_command_image() gives FALSE for a file that does not exist.
TEST(CommandImage, MissingFile)
{
    char out[MAX_PATH];
    EXPECT_FALSE(nb_command_image("C:\\no\\such\\neobox-file.exe -a", out, sizeof out));
}
