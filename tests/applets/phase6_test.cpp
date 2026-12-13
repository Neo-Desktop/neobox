// SPDX-License-Identifier: GPL-3.0-or-later
//
// phase6_test.cpp - Tests of the phase 6 applets: procdump, vmmap,
// winobj, loadorder, efsdump, regfind, turnedon, appcrash, wifi and
// lnkinfo.

#include <windows.h>

#include <gtest/gtest.h>

#include <cstring>
#include <string>
#include <vector>

#include "runner.h"

using nbtest::Quote;
using nbtest::RunNeobox;

namespace {

/*
 * Returns the process ID of the test program as text.
 */
std::string SelfPid()
{
    return std::to_string(static_cast<unsigned long>(GetCurrentProcessId()));
}

/*
 * Returns the size of a file in bytes, or 0 if the file does not
 * exist.
 */
unsigned long FileSize(const std::string &path)
{
    WIN32_FILE_ATTRIBUTE_DATA d;
    if (!GetFileAttributesExA(path.c_str(), GetFileExInfoStandard, &d))
        return 0;
    return d.nFileSizeLow;
}

/*
 * Appends a 16-bit or 32-bit little-endian value to buf.
 */
void Add(std::vector<unsigned char> &buf, unsigned long v, int bytes)
{
    for (int i = 0; i < bytes; i++)
        buf.push_back(static_cast<unsigned char>(v >> (8 * i)));
}

/*
 * Appends a StringData entry in UTF-16 (a 16-bit count, then the
 * characters) to buf. The text must be ASCII.
 */
void AddString(std::vector<unsigned char> &buf, const char *text)
{
    size_t n = std::strlen(text);
    Add(buf, static_cast<unsigned long>(n), 2);
    for (size_t i = 0; i < n; i++)
        Add(buf, static_cast<unsigned char>(text[i]), 2);
}

/*
 * Makes a shortcut file for the target "C:\nb-test\tool.exe" with a
 * comment, arguments, the hotkey Ctrl+Alt+N and the Minimized run
 * mode.
 */
std::vector<unsigned char> MakeShortcut()
{
    std::vector<unsigned char> b;
    const unsigned char clsid[16] = {0x01, 0x14, 0x02, 0, 0, 0, 0, 0,
                                     0xC0, 0,    0,    0, 0, 0, 0, 0x46};
    Add(b, 0x4C, 4);
    b.insert(b.end(), clsid, clsid + 16);
    Add(b, 0x02 | 0x04 | 0x20 | 0x80, 4); // LinkInfo, name, arguments, Unicode.
    Add(b, 0x20, 4);                      // Target attributes.
    for (int i = 0; i < 6; i++)
        Add(b, 0, 4); // Creation, access and write times.
    Add(b, 12345, 4); // Target size.
    Add(b, 0, 4);     // Icon index.
    Add(b, 7, 4);     // Minimized.
    Add(b, 0x064E, 2); // Ctrl+Alt+N.
    Add(b, 0, 2);
    Add(b, 0, 4);
    Add(b, 0, 4);
    // LinkInfo: header (0x1C bytes), VolumeID (0x11 bytes), base path, suffix.
    const char base[] = "C:\\nb-test\\tool.exe";
    unsigned long vol_off = 0x1C, base_off = vol_off + 0x11;
    unsigned long suffix_off = base_off + sizeof base;
    unsigned long size = suffix_off + 1;
    Add(b, size, 4);
    Add(b, 0x1C, 4);
    Add(b, 1, 4); // VolumeIDAndLocalBasePath.
    Add(b, vol_off, 4);
    Add(b, base_off, 4);
    Add(b, 0, 4);
    Add(b, suffix_off, 4);
    Add(b, 0x11, 4); // VolumeID size.
    Add(b, 3, 4);    // Fixed drive.
    Add(b, 0x1234, 4);
    Add(b, 0x10, 4); // Label offset.
    Add(b, 0, 1);    // Empty label.
    b.insert(b.end(), base, base + sizeof base);
    Add(b, 0, 1); // Empty suffix.
    AddString(b, "neobox comment");
    AddString(b, "-x file.txt");
    Add(b, 0, 4); // Terminal block.
    return b;
}

/*
 * Writes text as a UTF-16 file with a byte order mark.
 */
bool WriteUtf16(const std::string &path, const std::string &text)
{
    std::vector<unsigned char> b = {0xFF, 0xFE};
    for (char ch : text)
        Add(b, static_cast<unsigned char>(ch), 2);
    return nbtest::WriteFileBytes(path, b.data(), b.size());
}

} // namespace

// "procdump" writes a dump file of the test program.
TEST(Procdump, DumpsProcess)
{
    NB_REQUIRE_APPLET("procdump");
    std::string path = nbtest::MakeTempDir() + "self.dmp";
    auto r = RunNeobox("procdump " + SelfPid() + " " + Quote(path), 60000);
    NB_EXPECT_OUTPUT(r, "written");
    EXPECT_GT(FileSize(path), 1000ul) << r.output;
}

// "procdump" refuses a process that does not exist.
TEST(Procdump, UnknownProcess)
{
    NB_REQUIRE_APPLET("procdump");
    auto r = RunNeobox("procdump nb-no-such-process-42");
    NB_EXPECT_NO_CRASH(r);
    EXPECT_EQ(r.code, 1u);
}

// "vmmap -s" shows the memory summary of the test program.
TEST(Vmmap, Summary)
{
    NB_REQUIRE_APPLET("vmmap");
    auto r = RunNeobox("vmmap -s " + SelfPid());
    NB_EXPECT_OUTPUT(r, "Image");
    EXPECT_NE(r.output.find("Private Data"), std::string::npos) << r.output;
}

// "vmmap -c" writes CSV rows for the regions.
TEST(Vmmap, Csv)
{
    NB_REQUIRE_APPLET("vmmap");
    NB_EXPECT_OUTPUT(RunNeobox("vmmap -c " + SelfPid()), "\"Address\",\"Type\"");
}

// "winobj" lists the root of the object namespace.
TEST(Winobj, Root)
{
    NB_REQUIRE_APPLET("winobj");
    auto r = RunNeobox("winobj");
    NB_EXPECT_NO_CRASH(r);
    if (r.code == 0)
        EXPECT_NE(r.output.find("Directory"), std::string::npos) << r.output;
}

// "loadorder" does not crash and writes its header when it can read the
// services.
TEST(Loadorder, List)
{
    NB_REQUIRE_APPLET("loadorder");
    auto r = RunNeobox("loadorder -c");
    NB_EXPECT_NO_CRASH(r);
    if (r.code == 0)
        EXPECT_NE(r.output.find("\"Order\",\"Start\""), std::string::npos) << r.output;
}

// "efsdump" reports a file that is not encrypted.
TEST(Efsdump, PlainFile)
{
    NB_REQUIRE_APPLET("efsdump");
    std::string path = nbtest::MakeTempDir() + "plain.txt";
    ASSERT_TRUE(nbtest::WriteFileBytes(path, "abc", 3));
    auto r = RunNeobox("efsdump " + Quote(path));
    NB_EXPECT_NO_CRASH(r);
    if (r.code == 0)
        EXPECT_NE(r.output.find("not encrypted"), std::string::npos) << r.output;
}

// "efsdump" refuses a file that does not exist.
TEST(Efsdump, MissingFile)
{
    NB_REQUIRE_APPLET("efsdump");
    auto r = RunNeobox("efsdump C:\\nb-no-such-file-42.txt");
    NB_EXPECT_NO_CRASH(r);
    EXPECT_EQ(r.code, 1u);
}

// "regfind" finds the text in a key name, a value name, string data and
// DWORD data.
TEST(Regfind, FindsText)
{
    NB_REQUIRE_APPLET("regfind");
    const char *base = "Software\\neobox-test-rf";
    HKEY hk, sk;
    ASSERT_EQ(RegCreateKeyExA(HKEY_CURRENT_USER, base, 0, nullptr, 0, KEY_ALL_ACCESS, nullptr,
                              &hk, nullptr),
              ERROR_SUCCESS);
    RegSetValueExA(hk, "needle-name", 0, REG_SZ, reinterpret_cast<const BYTE *>("abc"), 4);
    RegSetValueExA(hk, "x", 0, REG_SZ, reinterpret_cast<const BYTE *>("hay needle-data"), 16);
    DWORD num = 0x1234;
    RegSetValueExA(hk, "num", 0, REG_DWORD, reinterpret_cast<const BYTE *>(&num), 4);
    RegCreateKeyExA(hk, "needle-key", 0, nullptr, 0, KEY_ALL_ACCESS, nullptr, &sk, nullptr);
    RegCloseKey(sk);
    RegCloseKey(hk);

    auto r = RunNeobox("regfind -c HKCU\\Software\\neobox-test-rf needle");
    auto d = RunNeobox("regfind -d -c HKCU\\Software\\neobox-test-rf 0x1234");
    auto x = RunNeobox("regfind -x HKCU\\Software\\neobox-test-rf needle");

    HKEY del;
    if (RegOpenKeyExA(HKEY_CURRENT_USER, base, 0, KEY_ALL_ACCESS, &del) == ERROR_SUCCESS) {
        RegDeleteKeyA(del, "needle-key");
        RegCloseKey(del);
    }
    RegDeleteKeyA(HKEY_CURRENT_USER, base);

    NB_EXPECT_OUTPUT(r, "\"Name\",\"HKCU\\Software\\neobox-test-rf\",\"needle-name\"");
    EXPECT_NE(r.output.find("\"Data\",\"HKCU\\Software\\neobox-test-rf\",\"x\""),
              std::string::npos)
        << r.output;
    EXPECT_NE(r.output.find("\"Key\",\"HKCU\\Software\\neobox-test-rf\\needle-key\""),
              std::string::npos)
        << r.output;
    NB_EXPECT_OUTPUT(d, "\"num\",\"REG_DWORD\",\"0x00001234 (4660)\"");
    NB_EXPECT_OUTPUT(x, "0 matches");
}

// "regfind" refuses a key that does not start with a root name.
TEST(Regfind, RejectsBadRoot)
{
    NB_REQUIRE_APPLET("regfind");
    auto r = RunNeobox("regfind NOPE\\Software x");
    NB_EXPECT_NO_CRASH(r);
    EXPECT_EQ(r.code, 1u);
}

// "turnedon" reads the event log without a crash.
TEST(Turnedon, NoCrash)
{
    NB_REQUIRE_APPLET("turnedon");
    NB_EXPECT_NO_CRASH(RunNeobox("turnedon -n 5"));
}

// "appcrash -f" reads a crash report in UTF-16.
TEST(Appcrash, ReadsReport)
{
    NB_REQUIRE_APPLET("appcrash");
    std::string dir = nbtest::MakeTempDir();
    ASSERT_TRUE(CreateDirectoryA((dir + "AppCrash_test").c_str(), nullptr));
    std::string text = "Version=1\r\n"
                       "EventType=APPCRASH\r\n"
                       "EventTime=133486382450000000\r\n"
                       "Sig[0].Name=Application Name\r\n"
                       "Sig[0].Value=crashy.exe\r\n"
                       "Sig[1].Name=Application Version\r\n"
                       "Sig[1].Value=1.2.3.4\r\n"
                       "Sig[3].Name=Fault Module Name\r\n"
                       "Sig[3].Value=bad.dll\r\n"
                       "Sig[6].Name=Exception Code\r\n"
                       "Sig[6].Value=c0000005\r\n"
                       "Sig[7].Name=Exception Offset\r\n"
                       "Sig[7].Value=0000000000001234\r\n"
                       "AppPath=C:\\nb\\crashy.exe\r\n";
    ASSERT_TRUE(WriteUtf16(dir + "AppCrash_test\\Report.wer", text));
    auto r = RunNeobox("appcrash -c -f " + Quote(dir));
    NB_EXPECT_OUTPUT(r, "\"APPCRASH\"");
    EXPECT_NE(r.output.find("\"crashy.exe\",\"1.2.3.4\",\"bad.dll\",\"c0000005\""),
              std::string::npos)
        << r.output;
    EXPECT_NE(r.output.find("2024"), std::string::npos) << r.output;
    auto none = RunNeobox("appcrash -f " + Quote(dir) + " nothing-here");
    NB_EXPECT_OUTPUT(none, "0 reports");
}

// "wifi" does not crash. Computers without Wi-Fi give an error or no
// access points.
TEST(Wifi, NoCrash)
{
    NB_REQUIRE_APPLET("wifi");
    NB_EXPECT_NO_CRASH(RunNeobox("wifi"));
}

// "lnkinfo" reads the fields of a shortcut file.
TEST(Lnkinfo, ReadsShortcut)
{
    NB_REQUIRE_APPLET("lnkinfo");
    std::string dir = nbtest::MakeTempDir();
    auto lnk = MakeShortcut();
    ASSERT_TRUE(nbtest::WriteFileBytes(dir + "tool.lnk", lnk.data(), lnk.size()));
    auto r = RunNeobox("lnkinfo " + Quote(dir + "tool.lnk"));
    NB_EXPECT_OUTPUT(r, "C:\\nb-test\\tool.exe");
    EXPECT_NE(r.output.find("-x file.txt"), std::string::npos) << r.output;
    EXPECT_NE(r.output.find("neobox comment"), std::string::npos) << r.output;
    EXPECT_NE(r.output.find("Ctrl+Alt+N"), std::string::npos) << r.output;
    EXPECT_NE(r.output.find("Minimized"), std::string::npos) << r.output;
    // The target does not exist, thus -b on the folder shows it.
    NB_EXPECT_OUTPUT(RunNeobox("lnkinfo -b -c " + Quote(dir)), "\"No\"");
}

// "lnkinfo" refuses a file that is not a shortcut.
TEST(Lnkinfo, RejectsOtherFile)
{
    NB_REQUIRE_APPLET("lnkinfo");
    std::string path = nbtest::MakeTempDir() + "x.lnk";
    ASSERT_TRUE(nbtest::WriteFileBytes(path, "not a shortcut", 14));
    auto r = RunNeobox("lnkinfo " + Quote(path));
    NB_EXPECT_NO_CRASH(r);
    EXPECT_EQ(r.code, 1u);
}
