// SPDX-License-Identifier: GPL-3.0-or-later
//
// phase7_test.cpp - Tests of the phase 7 applets: hashfiles, assoc,
// dnsquery, shares, routes, battery, rammap, regdelnull, recent and
// executed.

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
 * Sets a string value in a key under HKCU. The function makes the key
 * if it does not exist. name can be nullptr for the default value.
 * Returns true on success.
 */
bool SetString(const char *key, const char *name, const char *data)
{
    HKEY hk;
    if (RegCreateKeyExA(HKEY_CURRENT_USER, key, 0, nullptr, 0, KEY_ALL_ACCESS, nullptr, &hk,
                        nullptr) != ERROR_SUCCESS)
        return false;
    LONG rc = RegSetValueExA(hk, name, 0, REG_SZ, reinterpret_cast<const BYTE *>(data),
                             static_cast<DWORD>(std::strlen(data) + 1));
    RegCloseKey(hk);
    return rc == ERROR_SUCCESS;
}

/*
 * Deletes the key under root and all its subkeys.
 */
void DeleteTree(HKEY root, const std::string &key)
{
    HKEY hk;
    if (RegOpenKeyExA(root, key.c_str(), 0, KEY_ALL_ACCESS, &hk) == ERROR_SUCCESS) {
        char name[256];
        DWORD len = sizeof name;
        while (RegEnumKeyExA(hk, 0, name, &len, nullptr, nullptr, nullptr, nullptr) ==
               ERROR_SUCCESS) {
            DeleteTree(root, key + "\\" + name);
            len = sizeof name;
        }
        RegCloseKey(hk);
    }
    RegDeleteKeyA(root, key.c_str());
}

/* UNICODE_STRING and OBJECT_ATTRIBUTES for NtCreateKey. */
struct TestUstr {
    USHORT length;
    USHORT max_length;
    const WCHAR *buffer;
};
struct TestAttr {
    ULONG length;
    HANDLE root;
    TestUstr *name;
    ULONG attributes;
    void *security;
    void *qos;
};

/*
 * Makes the subkey "bad<NUL>key" under the open key parent with
 * NtCreateKey. Returns true on success. The Win32 functions cannot make
 * such a key.
 */
bool MakeNulKey(HKEY parent)
{
    typedef LONG(WINAPI * create_fn)(HANDLE *, ACCESS_MASK, TestAttr *, ULONG, void *, ULONG,
                                     ULONG *);
    auto create = reinterpret_cast<create_fn>(
        reinterpret_cast<void *>(GetProcAddress(GetModuleHandleA("ntdll.dll"), "NtCreateKey")));
    if (create == nullptr)
        return false;
    static const WCHAR name[] = {L'b', L'a', L'd', 0, L'k', L'e', L'y'};
    TestUstr us = {sizeof name, sizeof name, name};
    TestAttr oa = {sizeof oa, parent, &us, 0x40, nullptr, nullptr};
    HANDLE h = nullptr;
    ULONG disp = 0;
    if (create(&h, KEY_ALL_ACCESS, &oa, 0, nullptr, 0, &disp) < 0)
        return false;
    CloseHandle(h);
    return true;
}

} // namespace

// "hashfiles -c" shows the four hashes of "abc".
TEST(Hashfiles, KnownHashes)
{
    NB_REQUIRE_APPLET("hashfiles");
    std::string path = nbtest::MakeTempDir() + "abc.txt";
    ASSERT_TRUE(nbtest::WriteFileBytes(path, "abc", 3));
    auto r = RunNeobox("hashfiles -c " + Quote(path));
    NB_EXPECT_OUTPUT(r, "\"352441c2\",\"900150983cd24fb0d6963f7d28e17f72\"");
    EXPECT_NE(r.output.find("a9993e364706816aba3e25717850c26c9cd0d89d"), std::string::npos)
        << r.output;
    EXPECT_NE(r.output.find("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"),
              std::string::npos)
        << r.output;
}

// "hashfiles -v" checks a hash list in the format of sha256sum.
TEST(Hashfiles, VerifyList)
{
    NB_REQUIRE_APPLET("hashfiles");
    std::string dir = nbtest::MakeTempDir();
    ASSERT_TRUE(nbtest::WriteFileBytes(dir + "a.txt", "abc", 3));
    ASSERT_TRUE(nbtest::WriteFileBytes(dir + "b.txt", "xyz", 3));
    std::string list =
        "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad  a.txt\n"
        "900150983cd24fb0d6963f7d28e17f72 *b.txt\n";
    ASSERT_TRUE(nbtest::WriteFileBytes(dir + "sums.txt", list.data(), list.size()));
    auto r = RunNeobox("hashfiles -v " + Quote(dir + "sums.txt"));
    NB_EXPECT_NO_CRASH(r);
    EXPECT_EQ(r.code, 1u) << r.output;
    EXPECT_NE(r.output.find("a.txt: OK"), std::string::npos) << r.output;
    EXPECT_NE(r.output.find("b.txt: FAILED"), std::string::npos) << r.output;
    auto one = RunNeobox("hashfiles -a md5 " + Quote(dir + "a.txt"));
    NB_EXPECT_OUTPUT(one, "900150983cd24fb0d6963f7d28e17f72  ");
}

// "assoc" shows a test file type from HKCU\Software\Classes.
TEST(Assoc, ShowsType)
{
    NB_REQUIRE_APPLET("assoc");
    ASSERT_TRUE(SetString("Software\\Classes\\.nbtest", nullptr, "nbtest.file"));
    ASSERT_TRUE(SetString("Software\\Classes\\.nbtest", "Content Type", "text/x-nbtest"));
    ASSERT_TRUE(SetString("Software\\Classes\\nbtest.file", nullptr, "neobox test file"));
    ASSERT_TRUE(SetString("Software\\Classes\\nbtest.file\\shell\\open\\command", nullptr,
                          "nbview.exe \"%1\""));
    auto r = RunNeobox("assoc -c nbtest");
    DeleteTree(HKEY_CURRENT_USER, "Software\\Classes\\.nbtest");
    DeleteTree(HKEY_CURRENT_USER, "Software\\Classes\\nbtest.file");
    NB_EXPECT_OUTPUT(r, "\".nbtest\",\"nbtest.file\",\"neobox test file\",\"text/x-nbtest\"");
    EXPECT_NE(r.output.find("\"open\",\"nbview.exe \"\"%1\"\"\""), std::string::npos)
        << r.output;
}

// "assoc" refuses an extension that does not exist.
TEST(Assoc, UnknownExtension)
{
    NB_REQUIRE_APPLET("assoc");
    auto r = RunNeobox("assoc .nb-no-such-ext-42");
    NB_EXPECT_NO_CRASH(r);
    EXPECT_EQ(r.code, 1u);
}

// "dnsquery" refuses an unknown record type and does not crash on a
// query.
TEST(Dnsquery, Options)
{
    NB_REQUIRE_APPLET("dnsquery");
    auto bad = RunNeobox("dnsquery -t XYZ example.com");
    NB_EXPECT_NO_CRASH(bad);
    EXPECT_EQ(bad.code, 2u);
    NB_EXPECT_NO_CRASH(RunNeobox("dnsquery localhost"));
}

// "shares" does not crash.
TEST(Shares, NoCrash)
{
    NB_REQUIRE_APPLET("shares");
    NB_EXPECT_NO_CRASH(RunNeobox("shares"));
}

// "routes" shows the routing table, or a clear error.
TEST(Routes, List)
{
    NB_REQUIRE_APPLET("routes");
    auto r = RunNeobox("routes");
    NB_EXPECT_NO_CRASH(r);
    if (r.code == 0)
        EXPECT_NE(r.output.find("Destination"), std::string::npos) << r.output;
}

// "battery" shows the power source.
TEST(Battery, Shows)
{
    NB_REQUIRE_APPLET("battery");
    NB_EXPECT_OUTPUT(RunNeobox("battery"), "Power source");
}

// "rammap" shows the physical memory and refuses an unknown list.
TEST(Rammap, Summary)
{
    NB_REQUIRE_APPLET("rammap");
    NB_EXPECT_OUTPUT(RunNeobox("rammap"), "Physical memory");
    auto bad = RunNeobox("rammap -e nothing");
    NB_EXPECT_NO_CRASH(bad);
    EXPECT_EQ(bad.code, 2u);
}

// "regdelnull" finds and deletes a key with a NUL in the name.
TEST(Regdelnull, FindsAndDeletes)
{
    NB_REQUIRE_APPLET("regdelnull");
    const char *base = "Software\\neobox-test-rdn";
    HKEY hk;
    ASSERT_EQ(RegCreateKeyExA(HKEY_CURRENT_USER, base, 0, nullptr, 0, KEY_ALL_ACCESS, nullptr,
                              &hk, nullptr),
              ERROR_SUCCESS);
    HKEY ok;
    RegCreateKeyExA(hk, "plain", 0, nullptr, 0, KEY_ALL_ACCESS, nullptr, &ok, nullptr);
    RegCloseKey(ok);
    bool made = MakeNulKey(hk);
    RegCloseKey(hk);

    auto find = RunNeobox("regdelnull -s HKCU\\Software\\neobox-test-rdn");
    auto del = RunNeobox("regdelnull -s -d HKCU\\Software\\neobox-test-rdn");
    auto again = RunNeobox("regdelnull -s HKCU\\Software\\neobox-test-rdn");
    DeleteTree(HKEY_CURRENT_USER, base);

    if (made) {
        NB_EXPECT_OUTPUT(find, "neobox-test-rdn\\bad*key");
        EXPECT_NE(find.output.find("1 keys"), std::string::npos) << find.output;
        NB_EXPECT_OUTPUT(del, "1 deleted");
    } else {
        NB_EXPECT_OUTPUT(find, "0 keys");
    }
    NB_EXPECT_OUTPUT(again, "0 keys");
}

// "recent -f" reads the shortcuts of a folder, newest first.
TEST(Recent, ReadsFolder)
{
    NB_REQUIRE_APPLET("recent");
    std::string dir = nbtest::MakeTempDir();
    auto lnk = nbtest::MakeShortcut();
    ASSERT_TRUE(nbtest::WriteFileBytes(dir + "tool.exe.lnk", lnk.data(), lnk.size()));
    auto r = RunNeobox("recent -c -f " + Quote(dir));
    NB_EXPECT_OUTPUT(r, "\"Recent folder\",\"C:\\nb-test\\tool.exe\",\"tool.exe.lnk\"");
}

// "executed" decodes a UserAssist entry.
TEST(Executed, UserAssist)
{
    NB_REQUIRE_APPLET("executed");
    const std::string key = "Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\UserAssist\\"
                            "{00000000-0000-0000-0000-00000000nb42}";
    HKEY hk;
    ASSERT_EQ(RegCreateKeyExA(HKEY_CURRENT_USER, (key + "\\Count").c_str(), 0, nullptr, 0,
                              KEY_ALL_ACCESS, nullptr, &hk, nullptr),
              ERROR_SUCCESS);
    std::vector<unsigned char> data(72, 0);
    data[4] = 3; // Run count.
    // 2024-01-02 03:04:05 UTC as a FILETIME at offset 60.
    unsigned long long t = 133486382450000000ULL;
    for (int i = 0; i < 8; i++)
        data[60 + i] = static_cast<unsigned char>(t >> (8 * i));
    // ROT13 of "C:\nb\tool.exe".
    RegSetValueExA(hk, "P:\\ao\\gbby.rkr", 0, REG_BINARY, data.data(),
                   static_cast<DWORD>(data.size()));
    RegCloseKey(hk);
    auto r = RunNeobox("executed -c nb\\tool");
    DeleteTree(HKEY_CURRENT_USER, key);
    NB_EXPECT_OUTPUT(r, "\"C:\\nb\\tool.exe\",\"UserAssist\",\"3\",\"2024-01-0");
}
