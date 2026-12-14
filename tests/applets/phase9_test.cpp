// SPDX-License-Identifier: GPL-3.0-or-later
//
// phase9_test.cpp - Tests of the phase 9 applets: gdiview, heaps, smart,
// regsnap and resources.

#include <windows.h>

#include <gtest/gtest.h>

#include <cstring>
#include <string>

#include "runner.h"

using nbtest::Quote;
using nbtest::RunNeobox;

namespace {

/* The test key under HKCU for regsnap. */
const char kSnapKey[] = "Software\\neobox-test\\regsnap";

/*
 * Sets a string value in a key under HKCU, and makes the key if it
 * does not exist. Returns true on success.
 */
bool SetString(const std::string &key, const char *name, const char *data)
{
    HKEY hk;
    if (RegCreateKeyExA(HKEY_CURRENT_USER, key.c_str(), 0, nullptr, 0, KEY_ALL_ACCESS, nullptr,
                        &hk, nullptr) != ERROR_SUCCESS)
        return false;
    LONG rc = RegSetValueExA(hk, name, 0, REG_SZ, reinterpret_cast<const BYTE *>(data),
                             static_cast<DWORD>(strlen(data) + 1));
    RegCloseKey(hk);
    return rc == ERROR_SUCCESS;
}

/*
 * Deletes a key under HKCU and all its subkeys. Windows 9x
 * RegDeleteKey deletes subkeys too; on NT the function deletes them
 * first.
 */
void DeleteTree(const std::string &key)
{
    HKEY hk;
    if (RegOpenKeyExA(HKEY_CURRENT_USER, key.c_str(), 0, KEY_ALL_ACCESS, &hk) == ERROR_SUCCESS) {
        char sub[256];
        while (RegEnumKeyA(hk, 0, sub, sizeof sub) == ERROR_SUCCESS)
            DeleteTree(key + "\\" + sub);
        RegCloseKey(hk);
    }
    RegDeleteKeyA(HKEY_CURRENT_USER, key.c_str());
}

/*
 * Returns the path of a DLL in the system directory.
 */
std::string SystemFile(const char *name)
{
    char dir[MAX_PATH];
    GetSystemDirectoryA(dir, sizeof dir);
    return std::string(dir) + "\\" + name;
}

} // namespace

// gdiview writes CSV with the GDI and USER columns.
TEST(Gdiview, Csv)
{
    NB_REQUIRE_APPLET("gdiview");
    auto r = RunNeobox("gdiview -a -c");
    NB_EXPECT_OUTPUT(r, "\"PID\",\"Process\",\"GDI objects\"");
}

// gdiview with an unknown process shows only the header.
TEST(Gdiview, Filter)
{
    NB_REQUIRE_APPLET("gdiview");
    auto r = RunNeobox("gdiview -a nosuchprocess-xyz");
    NB_EXPECT_OUTPUT(r, "0 processes");
}

// heaps reads the heaps of this test program.
TEST(Heaps, OwnProcess)
{
    NB_REQUIRE_APPLET("heaps");
    auto r = RunNeobox("heaps -m 1000 -c " + std::to_string(GetCurrentProcessId()));
    NB_EXPECT_NO_CRASH(r);
    // Wine does not implement TH32CS_SNAPHEAPLIST. Windows does.
    if (r.code == 1 && r.output.find("(error 120)") != std::string::npos)
        GTEST_SKIP() << "this system has no heap snapshots: " << r.output;
    NB_EXPECT_OUTPUT(r, "\"Heap ID\",\"Default\"");
}

// heaps without a process gives the usage text.
TEST(Heaps, NoProcess)
{
    NB_REQUIRE_APPLET("heaps");
    auto r = RunNeobox("heaps");
    EXPECT_EQ(r.code, 2u) << r.output;
}

// smart does not crash. Without administrator rights or an ATA disk,
// it returns 1.
TEST(Smart, NoCrash)
{
    NB_REQUIRE_APPLET("smart");
    auto r = RunNeobox("smart -c");
    NB_EXPECT_NO_CRASH(r);
    EXPECT_TRUE(r.code == 0 || r.code == 1) << r.output;
    EXPECT_NE(r.output.find("\"Disk\",\"Model\""), std::string::npos) << r.output;
}

// regsnap finds an added, a changed and a removed value, and a removed
// key.
TEST(Regsnap, FindsChanges)
{
    NB_REQUIRE_APPLET("regsnap");
    const std::string key = kSnapKey;
    DeleteTree(key);
    ASSERT_TRUE(SetString(key, "Stay", "same"));
    ASSERT_TRUE(SetString(key, "Change", "before"));
    ASSERT_TRUE(SetString(key, "Remove", "gone"));
    ASSERT_TRUE(SetString(key + "\\OldKey", "x", "y"));
    std::string dir = nbtest::MakeTempDir();
    std::string snap1 = dir + "one.snap", snap2 = dir + "two.snap";

    auto r = RunNeobox("regsnap -s " + Quote(snap1) + " HKCU\\" + key);
    NB_EXPECT_OUTPUT(r, "Saved");

    ASSERT_TRUE(SetString(key, "Change", "after"));
    ASSERT_TRUE(SetString(key, "Added", "new"));
    HKEY hk;
    ASSERT_EQ(RegOpenKeyExA(HKEY_CURRENT_USER, key.c_str(), 0, KEY_ALL_ACCESS, &hk),
              ERROR_SUCCESS);
    RegDeleteValueA(hk, "Remove");
    RegCloseKey(hk);
    DeleteTree(key + "\\OldKey");

    r = RunNeobox("regsnap -c " + Quote(snap1));
    NB_EXPECT_OUTPUT(r, "\"Changed\"");
    EXPECT_NE(r.output.find("\"Change\",\"before\",\"after\""), std::string::npos) << r.output;
    EXPECT_NE(r.output.find("\"Added\""), std::string::npos) << r.output;
    EXPECT_NE(r.output.find("\"new\""), std::string::npos) << r.output;
    EXPECT_NE(r.output.find("\"Remove\",\"gone\""), std::string::npos) << r.output;
    EXPECT_NE(r.output.find("OldKey"), std::string::npos) << r.output;
    EXPECT_EQ(r.output.find("\"Stay\""), std::string::npos) << r.output;

    // Two files: the second snapshot has the changes.
    r = RunNeobox("regsnap -s " + Quote(snap2) + " HKEY_CURRENT_USER\\" + key);
    NB_EXPECT_OUTPUT(r, "Saved");
    r = RunNeobox("regsnap " + Quote(snap1) + " " + Quote(snap2));
    NB_EXPECT_OUTPUT(r, "Changed");
    EXPECT_NE(r.output.find("before -> after"), std::string::npos) << r.output;
    DeleteTree("Software\\neobox-test");
}

// regsnap refuses a file that is not a snapshot.
TEST(Regsnap, BadFile)
{
    NB_REQUIRE_APPLET("regsnap");
    std::string path = nbtest::MakeTempDir() + "bad.snap";
    nbtest::WriteFileBytes(path, "hello\n", 6);
    auto r = RunNeobox("regsnap " + Quote(path));
    EXPECT_EQ(r.code, 1u) << r.output;
    EXPECT_NE(r.output.find("not a regsnap file"), std::string::npos) << r.output;
}

// resources lists the icon groups of shell32.dll and saves them as
// .ico files.
TEST(Resources, IconsOfShell32)
{
    NB_REQUIRE_APPLET("resources");
    std::string out = nbtest::MakeTempDir() + "icons";
    auto r = RunNeobox("resources -t group_icon -x " + Quote(out) + " -c " +
                       Quote(SystemFile("shell32.dll")));
    NB_EXPECT_OUTPUT(r, "\"group_icon\"");
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA((out + "\\*.ico").c_str(), &fd);
    ASSERT_NE(h, INVALID_HANDLE_VALUE) << r.output;
    FindClose(h);
    std::string first = out + "\\" + fd.cFileName;
    HANDLE f = CreateFileA(first.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                           0, nullptr);
    ASSERT_NE(f, INVALID_HANDLE_VALUE);
    BYTE head[6] = {0};
    DWORD got = 0;
    ReadFile(f, head, sizeof head, &got, nullptr);
    CloseHandle(f);
    // An .ico file starts with 0, 0, then type 1.
    EXPECT_EQ(got, 6u);
    EXPECT_EQ(head[0], 0);
    EXPECT_EQ(head[2], 1);
}

// resources shows an error for a file that is not there.
TEST(Resources, MissingFile)
{
    NB_REQUIRE_APPLET("resources");
    auto r = RunNeobox("resources C:\\no\\such\\file.dll");
    NB_EXPECT_NO_CRASH(r);
    EXPECT_EQ(r.code, 1u) << r.output;
}
