// SPDX-License-Identifier: GPL-3.0-or-later
//
// phase4_test.cpp - Tests of the phase 4 applets: exports, coreinfo,
// clockres, pipelist, sync, diskext, regjump, accesschk, bsod, devices
// and netif.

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
 * Writes a 32-bit or 64-bit value in little-endian order into buf at
 * off.
 */
void Put(std::vector<unsigned char> &buf, size_t off, unsigned long long v, int bytes)
{
    for (int i = 0; i < bytes; i++)
        buf[off + i] = static_cast<unsigned char>(v >> (8 * i));
}

/*
 * Makes the header of a 64-bit kernel dump with a bug check code, four
 * parameters and a crash time (FILETIME value).
 */
std::vector<unsigned char> Dump64(unsigned long code, unsigned long long p1,
                                  unsigned long long time)
{
    std::vector<unsigned char> d(8192, 0);
    std::memcpy(d.data(), "PAGEDU64", 8);
    Put(d, 0x08, 0xF, 4);
    Put(d, 0x0C, 22631, 4);
    Put(d, 0x34, 8, 4);
    Put(d, 0x38, code, 4);
    Put(d, 0x40, p1, 8);
    Put(d, 0x48, 2, 8);
    Put(d, 0x50, 0, 8);
    Put(d, 0x58, 0xfffff80312345678ULL, 8);
    Put(d, 0xFA8, time, 8);
    return d;
}

/*
 * Makes the header of a 32-bit kernel dump with a bug check code and a
 * crash time (FILETIME value).
 */
std::vector<unsigned char> Dump32(unsigned long code, unsigned long long time)
{
    std::vector<unsigned char> d(4096, 0);
    std::memcpy(d.data(), "PAGEDUMP", 8);
    Put(d, 0x08, 0xF, 4);
    Put(d, 0x0C, 2600, 4);
    Put(d, 0x24, 1, 4);
    Put(d, 0x28, code, 4);
    Put(d, 0x2C, 0xc0000005UL, 4);
    Put(d, 0xFC0, time, 8);
    return d;
}

/*
 * Reads the LastKey value of Registry Editor into out. Returns false if
 * the value does not exist.
 */
bool ReadLastKey(const char *path, std::string *out)
{
    HKEY k;
    char buf[1024] = "";
    DWORD len = sizeof buf - 1, type = 0;
    if (RegOpenKeyExA(HKEY_CURRENT_USER, path, 0, KEY_QUERY_VALUE, &k) != ERROR_SUCCESS)
        return false;
    LONG rc = RegQueryValueExA(k, "LastKey", nullptr, &type, reinterpret_cast<BYTE *>(buf), &len);
    RegCloseKey(k);
    if (rc != ERROR_SUCCESS || type != REG_SZ)
        return false;
    *out = buf;
    return true;
}

} // namespace

// "exports" finds GetProcAddress in kernel32.dll.
TEST(Exports, Kernel32)
{
    NB_REQUIRE_APPLET("exports");
    NB_EXPECT_OUTPUT(RunNeobox("exports kernel32.dll"), "GetProcAddress");
}

// "exports -f" shows only the matching functions, and "-c" writes CSV.
TEST(Exports, FilterAndCsv)
{
    NB_REQUIRE_APPLET("exports");
    auto r = RunNeobox("exports -c -f getprocaddr kernel32.dll");
    NB_EXPECT_OUTPUT(r, "File,Function,Ordinal,Address,Forwarded To");
    EXPECT_NE(r.output.find("GetProcAddress"), std::string::npos) << r.output;
    EXPECT_EQ(r.output.find("CreateFileA"), std::string::npos) << r.output;
}

// "exports" refuses a file that is not a PE file.
TEST(Exports, RejectsTextFile)
{
    NB_REQUIRE_APPLET("exports");
    std::string path = nbtest::MakeTempDir() + "\\not-pe.dll";
    ASSERT_TRUE(nbtest::WriteFileBytes(path, "MZ but not a PE file at all......"
                                             "..................................",
                                       66));
    auto r = RunNeobox("exports " + Quote(path));
    NB_EXPECT_NO_CRASH(r);
    EXPECT_EQ(r.code, 1u);
    EXPECT_NE(r.output.find("not a valid PE file"), std::string::npos) << r.output;
}

// "coreinfo -f" shows the processor features.
TEST(Coreinfo, Features)
{
    NB_REQUIRE_APPLET("coreinfo");
    auto r = RunNeobox("coreinfo -f");
    NB_EXPECT_OUTPUT(r, "Family");
    EXPECT_NE(r.output.find("SSE2"), std::string::npos) << r.output;
}

// "coreinfo" without options shows the cores too.
TEST(Coreinfo, All)
{
    NB_REQUIRE_APPLET("coreinfo");
    NB_EXPECT_OUTPUT(RunNeobox("coreinfo"), "Logical processors");
}

// "clockres" shows the timer resolution.
TEST(Clockres, Shows)
{
    NB_REQUIRE_APPLET("clockres");
    NB_EXPECT_OUTPUT(RunNeobox("clockres"), "timer");
}

// "pipelist" does not crash, and writes its header when it can read
// the pipes.
TEST(Pipelist, NoCrash)
{
    NB_REQUIRE_APPLET("pipelist");
    auto r = RunNeobox("pipelist");
    NB_EXPECT_NO_CRASH(r);
    if (r.code == 0)
        EXPECT_NE(r.output.find("Pipe Name"), std::string::npos) << r.output;
}

// "sync" refuses text that is not a drive letter.
TEST(Sync, RejectsBadDrive)
{
    NB_REQUIRE_APPLET("sync");
    auto r = RunNeobox("sync 7x");
    NB_EXPECT_NO_CRASH(r);
    EXPECT_EQ(r.code, 1u);
    EXPECT_NE(r.output.find("not a drive letter"), std::string::npos) << r.output;
}

// "diskext" refuses text that is not a drive letter, and does not crash
// on drive C.
TEST(Diskext, Drives)
{
    NB_REQUIRE_APPLET("diskext");
    auto bad = RunNeobox("diskext 7x");
    NB_EXPECT_NO_CRASH(bad);
    EXPECT_EQ(bad.code, 1u);
    auto c = RunNeobox("diskext c");
    NB_EXPECT_NO_CRASH(c);
    EXPECT_NE(c.output.find("Volume C:"), std::string::npos) << c.output;
}

// "regjump -p" writes the full key and the LastKey value of Registry
// Editor, and does not start Registry Editor.
TEST(Regjump, SetsLastKey)
{
    NB_REQUIRE_APPLET("regjump");
    const char *path = "Software\\Microsoft\\Windows\\CurrentVersion\\Applets\\Regedit";
    std::string old;
    bool had = ReadLastKey(path, &old);

    auto r = RunNeobox("regjump -p HKLM\\Software\\Microsoft\\");
    NB_EXPECT_OUTPUT(r, "HKEY_LOCAL_MACHINE\\Software\\Microsoft");
    std::string now;
    ASSERT_TRUE(ReadLastKey(path, &now));
    EXPECT_NE(now.find("\\HKEY_LOCAL_MACHINE\\Software\\Microsoft"), std::string::npos) << now;

    HKEY k;
    if (RegOpenKeyExA(HKEY_CURRENT_USER, path, 0, KEY_SET_VALUE, &k) == ERROR_SUCCESS) {
        if (had)
            RegSetValueExA(k, "LastKey", 0, REG_SZ, reinterpret_cast<const BYTE *>(old.c_str()),
                           static_cast<DWORD>(old.size() + 1));
        else
            RegDeleteValueA(k, "LastKey");
        RegCloseKey(k);
    }
}

// "regjump" refuses a key without a known root.
TEST(Regjump, RejectsUnknownRoot)
{
    NB_REQUIRE_APPLET("regjump");
    auto r = RunNeobox("regjump -p HKXX\\Software");
    NB_EXPECT_NO_CRASH(r);
    EXPECT_EQ(r.code, 1u);
}

// "accesschk" shows the permissions of a directory.
TEST(Accesschk, Directory)
{
    NB_REQUIRE_APPLET("accesschk");
    std::string dir = nbtest::MakeTempDir();
    auto r = RunNeobox("accesschk " + Quote(dir));
    NB_EXPECT_NO_CRASH(r);
    EXPECT_EQ(r.code, 0u) << r.output;
}

// "accesschk -k" reads the permissions of a registry key.
TEST(Accesschk, RegistryKey)
{
    NB_REQUIRE_APPLET("accesschk");
    NB_EXPECT_NO_CRASH(RunNeobox("accesschk -k HKCU\\Software"));
}

// "accesschk" refuses an account that does not exist.
TEST(Accesschk, UnknownAccount)
{
    NB_REQUIRE_APPLET("accesschk");
    auto r = RunNeobox("accesschk nb-no-such-account-42 C:\\");
    NB_EXPECT_NO_CRASH(r);
    EXPECT_EQ(r.code, 1u);
}

// "bsod" reads the bug check code, the parameters and the time of 64-bit
// and 32-bit dump headers.
TEST(Bsod, ReadsDumpHeaders)
{
    NB_REQUIRE_APPLET("bsod");
    std::string dir = nbtest::MakeTempDir();
    // 2024-01-02 03:04:05 UTC as a FILETIME.
    const unsigned long long t = 133486382450000000ULL;
    auto d64 = Dump64(0xD1, 0x28, t);
    auto d32 = Dump32(0x50, t);
    ASSERT_TRUE(nbtest::WriteFileBytes(dir + "\\a64.dmp", d64.data(), d64.size()));
    ASSERT_TRUE(nbtest::WriteFileBytes(dir + "\\b32.dmp", d32.data(), d32.size()));

    auto r = RunNeobox("bsod -c " + Quote(dir));
    NB_EXPECT_OUTPUT(r, "DRIVER_IRQL_NOT_LESS_OR_EQUAL");
    EXPECT_NE(r.output.find("\"0x000000d1\""), std::string::npos) << r.output;
    EXPECT_NE(r.output.find("\"0000000000000028\""), std::string::npos) << r.output;
    EXPECT_NE(r.output.find("\"fffff80312345678\""), std::string::npos) << r.output;
    EXPECT_NE(r.output.find("PAGE_FAULT_IN_NONPAGED_AREA"), std::string::npos) << r.output;
    EXPECT_NE(r.output.find("\"c0000005\""), std::string::npos) << r.output;
    EXPECT_NE(r.output.find("2024"), std::string::npos) << r.output;
}

// "bsod" refuses a file that is not a dump.
TEST(Bsod, RejectsOtherFile)
{
    NB_REQUIRE_APPLET("bsod");
    std::string path = nbtest::MakeTempDir() + "\\x.dmp";
    ASSERT_TRUE(nbtest::WriteFileBytes(path, "not a dump", 10));
    auto r = RunNeobox("bsod " + Quote(path));
    NB_EXPECT_NO_CRASH(r);
    EXPECT_EQ(r.code, 1u);
}

// "devices" lists the devices without a crash.
TEST(Devices, List)
{
    NB_REQUIRE_APPLET("devices");
    NB_EXPECT_OUTPUT(RunNeobox("devices"), "devices.");
}

// "devices -c" writes CSV.
TEST(Devices, Csv)
{
    NB_REQUIRE_APPLET("devices");
    NB_EXPECT_OUTPUT(RunNeobox("devices -a -c"), "Name,Class,Manufacturer,Service,State");
}

// "netif" lists the network adapters.
TEST(Netif, List)
{
    NB_REQUIRE_APPLET("netif");
    NB_EXPECT_OUTPUT(RunNeobox("netif"), "network adapters.");
}
