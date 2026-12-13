// SPDX-License-Identifier: GPL-3.0-or-later
//
// phase5_test.cpp - Tests of the phase 5 applets: hex2dec, findlinks,
// contig, ntfsinfo, logonsessions, ru, cacheset, drivers, uninstall and
// monitors.

#include <windows.h>

#include <gtest/gtest.h>

#include <cstring>
#include <string>

#include "runner.h"

using nbtest::Quote;
using nbtest::RunNeobox;

namespace {

/*
 * Makes a key under HKCU and sets string values in it. values is a
 * list of name and data pairs that ends with nullptr. Returns true on
 * success.
 */
bool MakeKey(const char *path, const char *const *values)
{
    HKEY hk;
    if (RegCreateKeyExA(HKEY_CURRENT_USER, path, 0, nullptr, 0, KEY_ALL_ACCESS, nullptr, &hk,
                        nullptr) != ERROR_SUCCESS)
        return false;
    bool ok = true;
    for (; values[0] != nullptr; values += 2) {
        DWORD len = static_cast<DWORD>(std::strlen(values[1]) + 1);
        ok = ok && RegSetValueExA(hk, values[0], 0, REG_SZ,
                                  reinterpret_cast<const BYTE *>(values[1]), len) == ERROR_SUCCESS;
    }
    RegCloseKey(hk);
    return ok;
}

/*
 * Removes a key under HKCU and its subkeys. The key can have one level
 * of subkeys.
 */
void RemoveKey(const char *path)
{
    HKEY hk;
    if (RegOpenKeyExA(HKEY_CURRENT_USER, path, 0, KEY_ALL_ACCESS, &hk) == ERROR_SUCCESS) {
        char name[256];
        DWORD len = sizeof name;
        while (RegEnumKeyExA(hk, 0, name, &len, nullptr, nullptr, nullptr, nullptr) ==
               ERROR_SUCCESS) {
            RegDeleteKeyA(hk, name);
            len = sizeof name;
        }
        RegCloseKey(hk);
    }
    RegDeleteKeyA(HKEY_CURRENT_USER, path);
}

/*
 * Makes a correct 128-byte EDID block. The monitor is digital and has
 * an image size of 52 x 29 cm. Its name is "NEOBOX TEST", its ID is
 * "NBX1234" and its resolution is 1920 x 1080.
 */
void MakeEdid(unsigned char *e)
{
    std::memset(e, 0, 128);
    const unsigned char header[8] = {0, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0};
    std::memcpy(e, header, 8);
    // "NBX": N=14, B=2, X=24.
    unsigned id = (14u << 10) | (2u << 5) | 24u;
    e[8] = static_cast<unsigned char>(id >> 8);
    e[9] = static_cast<unsigned char>(id);
    e[10] = 0x34;
    e[11] = 0x12;
    e[12] = 7;
    e[16] = 10;
    e[17] = 33; // 2023
    e[18] = 1;
    e[19] = 4;
    e[20] = 0x80;
    e[21] = 52;
    e[22] = 29;
    // Detailed timing: 148.5 MHz, 1920 x 1080.
    unsigned char *t = e + 54;
    t[0] = 0x02;
    t[1] = 0x3A;
    t[2] = 1920 & 0xFF;
    t[4] = (1920 >> 8) << 4;
    t[5] = 1080 & 0xFF;
    t[7] = (1080 >> 8) << 4;
    // Monitor name descriptor.
    unsigned char *n = e + 72;
    n[3] = 0xFC;
    std::memcpy(n + 5, "NEOBOX TEST\n ", 13);
    unsigned sum = 0;
    for (int i = 0; i < 127; i++)
        sum += e[i];
    e[127] = static_cast<unsigned char>(256 - (sum & 0xFF));
}

} // namespace

// "hex2dec" converts in both directions.
TEST(Hex2dec, Converts)
{
    NB_REQUIRE_APPLET("hex2dec");
    auto r = RunNeobox("hex2dec 0x1F 255 xFFFFFFFFFF -1");
    NB_EXPECT_OUTPUT(r, "0x1F = 31");
    EXPECT_NE(r.output.find("255 = 0xFF"), std::string::npos) << r.output;
    EXPECT_NE(r.output.find("xFFFFFFFFFF = 1099511627775"), std::string::npos) << r.output;
    EXPECT_NE(r.output.find("-1 = 0xFFFFFFFFFFFFFFFF"), std::string::npos) << r.output;
}

// "hex2dec" refuses text that is not a number.
TEST(Hex2dec, RejectsText)
{
    NB_REQUIRE_APPLET("hex2dec");
    auto r = RunNeobox("hex2dec 0xZZ");
    NB_EXPECT_NO_CRASH(r);
    EXPECT_EQ(r.code, 1u);
}

// "findlinks" shows the file index of a file and its hard links.
TEST(Findlinks, ShowsLinks)
{
    NB_REQUIRE_APPLET("findlinks");
    std::string dir = nbtest::MakeTempDir();
    ASSERT_TRUE(nbtest::WriteFileBytes(dir + "a.txt", "abc", 3));
    CreateHardLinkA((dir + "b.txt").c_str(), (dir + "a.txt").c_str(), nullptr);
    auto r = RunNeobox("findlinks " + Quote(dir + "a.txt"));
    NB_EXPECT_OUTPUT(r, "Index:");
    EXPECT_NE(r.output.find("Links:"), std::string::npos) << r.output;
}

// "findlinks" refuses a file that does not exist.
TEST(Findlinks, MissingFile)
{
    NB_REQUIRE_APPLET("findlinks");
    auto r = RunNeobox("findlinks C:\\nb-no-such-file-42.txt");
    NB_EXPECT_NO_CRASH(r);
    EXPECT_EQ(r.code, 1u);
}

// "contig -a" does not crash. If the file system gives the fragments,
// the applet writes the summary.
TEST(Contig, Analyze)
{
    NB_REQUIRE_APPLET("contig");
    std::string dir = nbtest::MakeTempDir();
    std::string data(100000, 'x');
    ASSERT_TRUE(nbtest::WriteFileBytes(dir + "c.bin", data.data(), data.size()));
    auto r = RunNeobox("contig -a " + Quote(dir + "c.bin"));
    NB_EXPECT_NO_CRASH(r);
    EXPECT_NE(r.output.find("Summary"), std::string::npos) << r.output;
}

// "contig" with no file writes the usage text.
TEST(Contig, Usage)
{
    NB_REQUIRE_APPLET("contig");
    auto r = RunNeobox("contig -a");
    NB_EXPECT_NO_CRASH(r);
    EXPECT_EQ(r.code, 2u);
}

// "ntfsinfo" refuses text that is not a drive letter.
TEST(Ntfsinfo, RejectsBadDrive)
{
    NB_REQUIRE_APPLET("ntfsinfo");
    auto r = RunNeobox("ntfsinfo 7x");
    NB_EXPECT_NO_CRASH(r);
    EXPECT_EQ(r.code, 2u);
}

// "ntfsinfo c" does not crash.
TEST(Ntfsinfo, NoCrash)
{
    NB_REQUIRE_APPLET("ntfsinfo");
    NB_EXPECT_NO_CRASH(RunNeobox("ntfsinfo c"));
}

// "logonsessions" does not crash, and "-c" writes the CSV header when
// Windows gives the sessions.
TEST(Logonsessions, NoCrash)
{
    NB_REQUIRE_APPLET("logonsessions");
    NB_EXPECT_NO_CRASH(RunNeobox("logonsessions -p"));
    auto r = RunNeobox("logonsessions -c");
    NB_EXPECT_NO_CRASH(r);
    if (r.code == 0)
        EXPECT_NE(r.output.find("\"Logon session\""), std::string::npos) << r.output;
}

// "ru" counts the subkeys and the values of a test key.
TEST(Ru, CountsKey)
{
    NB_REQUIRE_APPLET("ru");
    const char *base = "Software\\neobox-test-ru";
    const char *const values[] = {"one", "1234567890", "two", "abc", nullptr};
    const char *const none[] = {nullptr};
    ASSERT_TRUE(MakeKey(base, values));
    ASSERT_TRUE(MakeKey("Software\\neobox-test-ru\\sub", values));
    ASSERT_TRUE(MakeKey("Software\\neobox-test-ru\\empty", none));
    auto r = RunNeobox("ru -c -l 1 HKCU\\Software\\neobox-test-ru");
    RemoveKey(base);
    NB_EXPECT_OUTPUT(r, "Size,Subkeys,Values,Path");
    // The start key: 2 subkeys and 4 values.
    EXPECT_NE(r.output.find(",2,4,\"HKCU\\Software\\neobox-test-ru\""), std::string::npos)
        << r.output;
    EXPECT_NE(r.output.find(",0,2,\"HKCU\\Software\\neobox-test-ru\\sub\""), std::string::npos)
        << r.output;
}

// "ru" refuses a key that does not start with a root name.
TEST(Ru, RejectsBadRoot)
{
    NB_REQUIRE_APPLET("ru");
    auto r = RunNeobox("ru NOPE\\Software");
    NB_EXPECT_NO_CRASH(r);
    EXPECT_EQ(r.code, 1u);
}

// "cacheset" shows the cache size, or a clear error.
TEST(Cacheset, Shows)
{
    NB_REQUIRE_APPLET("cacheset");
    auto r = RunNeobox("cacheset");
    NB_EXPECT_NO_CRASH(r);
    if (r.code == 0)
        EXPECT_NE(r.output.find("Current size"), std::string::npos) << r.output;
}

// "cacheset" refuses a minimum that is larger than the maximum.
TEST(Cacheset, RejectsBadRange)
{
    NB_REQUIRE_APPLET("cacheset");
    auto r = RunNeobox("cacheset 2000 1000");
    NB_EXPECT_NO_CRASH(r);
    EXPECT_EQ(r.code, 2u);
}

// "drivers" lists the drivers without a crash.
TEST(Drivers, List)
{
    NB_REQUIRE_APPLET("drivers");
    auto r = RunNeobox("drivers -v");
    NB_EXPECT_NO_CRASH(r);
    if (r.code == 0)
        EXPECT_NE(r.output.find("drivers"), std::string::npos) << r.output;
}

// "uninstall" finds a test program in the HKCU Uninstall key.
TEST(Uninstall, FindsProgram)
{
    NB_REQUIRE_APPLET("uninstall");
    const char *key = "Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\neobox-test-app";
    const char *const values[] = {"DisplayName",     "neobox test app",
                                  "DisplayVersion",  "1.2.3",
                                  "Publisher",       "neobox project",
                                  "InstallDate",     "20240102",
                                  "UninstallString", "C:\\nb\\remove.exe /x",
                                  nullptr};
    ASSERT_TRUE(MakeKey(key, values));
    auto r = RunNeobox("uninstall -c \"neobox test\"");
    auto plain = RunNeobox("uninstall \"neobox test\"");
    RemoveKey(key);
    NB_EXPECT_OUTPUT(r, "\"neobox test app\",\"1.2.3\",\"neobox project\",\"2024-01-02\",\"HKCU\"");
    EXPECT_NE(r.output.find("remove.exe /x"), std::string::npos) << r.output;
    NB_EXPECT_OUTPUT(plain, "1 programs");
}

// "monitors -f" reads an EDID file.
TEST(Monitors, ReadsEdidFile)
{
    NB_REQUIRE_APPLET("monitors");
    unsigned char e[128];
    MakeEdid(e);
    std::string path = nbtest::MakeTempDir() + "m.bin";
    ASSERT_TRUE(nbtest::WriteFileBytes(path, e, sizeof e));
    auto r = RunNeobox("monitors -f " + Quote(path));
    NB_EXPECT_OUTPUT(r, "NEOBOX TEST");
    EXPECT_NE(r.output.find("NBX1234"), std::string::npos) << r.output;
    EXPECT_NE(r.output.find("1920 x 1080"), std::string::npos) << r.output;
    EXPECT_NE(r.output.find("23.4 inch"), std::string::npos) << r.output;
    EXPECT_NE(r.output.find("week 10, 2023"), std::string::npos) << r.output;
    EXPECT_EQ(r.output.find("bad checksum"), std::string::npos) << r.output;
}

// "monitors -f" refuses a file that is not an EDID.
TEST(Monitors, RejectsOtherFile)
{
    NB_REQUIRE_APPLET("monitors");
    std::string path = nbtest::MakeTempDir() + "x.bin";
    std::string data(128, 'x');
    ASSERT_TRUE(nbtest::WriteFileBytes(path, data.data(), data.size()));
    auto r = RunNeobox("monitors -f " + Quote(path));
    NB_EXPECT_NO_CRASH(r);
    EXPECT_EQ(r.code, 1u);
}

// "monitors" reads the registry without a crash.
TEST(Monitors, Registry)
{
    NB_REQUIRE_APPLET("monitors");
    NB_EXPECT_NO_CRASH(RunNeobox("monitors"));
}
