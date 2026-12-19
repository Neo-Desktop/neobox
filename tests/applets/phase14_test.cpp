// SPDX-License-Identifier: GPL-3.0-or-later
//
// phase14_test.cpp - Tests of the phase 14 applets: wincmd, the
// clipboard history mode, activity, events, dnscache, netlog and
// opensave.

#include <windows.h>

#include <gtest/gtest.h>

#include <cstdio>
#include <string>

#include "runner.h"

using nbtest::MakeTempDir;
using nbtest::Quote;
using nbtest::RunNeobox;
using nbtest::WriteFileBytes;

namespace {

/*
 * Waits 1.5 seconds, then puts a text on the clipboard with the
 * clipboard applet. Runs in a thread while the history mode waits.
 */
DWORD WINAPI SetClipLater(LPVOID)
{
    Sleep(1500);
    RunNeobox("clipboard -s \"neobox history test\"");
    return 0;
}

/*
 * Reads a whole file into a string. Returns "" if the file does not
 * exist.
 */
std::string ReadAll(const std::string &path)
{
    std::string out;
    FILE *f = fopen(path.c_str(), "rb");
    if (f == nullptr)
        return out;
    char buf[4096];
    size_t n;
    while ((n = fread(buf, 1, sizeof buf, f)) > 0)
        out.append(buf, n);
    fclose(f);
    return out;
}

} // namespace

// wincmd list shows the commands.
TEST(Wincmd, List)
{
    NB_REQUIRE_APPLET("wincmd");
    auto r = RunNeobox("wincmd list");
    NB_EXPECT_OUTPUT(r, "monitor off|on|lowpower");
    EXPECT_NE(r.output.find("regsetval"), std::string::npos) << r.output;
}

// wincmd refuses an unknown command and a wrong number of arguments.
TEST(Wincmd, BadCommand)
{
    NB_REQUIRE_APPLET("wincmd");
    EXPECT_EQ(RunNeobox("wincmd nothing").code, 2u);
    EXPECT_EQ(RunNeobox("wincmd setcursor 1").code, 2u);
    EXPECT_EQ(RunNeobox("wincmd").code, 2u);
}

// wincmd regsetval writes a value and regdelval deletes it.
TEST(Wincmd, Registry)
{
    NB_REQUIRE_APPLET("wincmd");
    const char *key = "Software\\neobox-test\\wincmd";
    auto set = RunNeobox("wincmd regsetval dword HKCU\\Software\\neobox-test\\wincmd Count 42");
    ASSERT_EQ(set.code, 0u) << set.output;
    DWORD v = 0, size = sizeof v;
    HKEY k;
    ASSERT_EQ(RegOpenKeyExA(HKEY_CURRENT_USER, key, 0, KEY_READ, &k), ERROR_SUCCESS);
    EXPECT_EQ(RegQueryValueExA(k, "Count", nullptr, nullptr, reinterpret_cast<BYTE *>(&v), &size),
              ERROR_SUCCESS);
    EXPECT_EQ(v, 42u);
    auto del = RunNeobox("wincmd regdelval HKCU\\Software\\neobox-test\\wincmd Count");
    EXPECT_EQ(del.code, 0u) << del.output;
    size = sizeof v;
    EXPECT_NE(RegQueryValueExA(k, "Count", nullptr, nullptr, reinterpret_cast<BYTE *>(&v), &size),
              ERROR_SUCCESS);
    RegCloseKey(k);
    RegDeleteKeyA(HKEY_CURRENT_USER, key);
    RegDeleteKeyA(HKEY_CURRENT_USER, "Software\\neobox-test");
}

// wincmd script runs the commands of a file and ignores comments.
TEST(Wincmd, Script)
{
    NB_REQUIRE_APPLET("wincmd");
    std::string path = MakeTempDir() + "script.txt";
    const char text[] = "# A comment\r\necho \"hello from\" script\r\nwait 10\r\n";
    ASSERT_TRUE(WriteFileBytes(path, text, sizeof text - 1));
    NB_EXPECT_OUTPUT(RunNeobox("wincmd script " + Quote(path)), "hello from script");
}

// wincmd win gives exit code 1 if no window agrees.
TEST(Wincmd, NoWindow)
{
    NB_REQUIRE_APPLET("wincmd");
    EXPECT_EQ(RunNeobox("wincmd win min no-such-window-title-xyz").code, 1u);
}

// clipboard -m saves a new clipboard text in the folder.
TEST(Clipboard, History)
{
    NB_REQUIRE_APPLET("clipboard");
    std::string dir = MakeTempDir() + "clips";
    HANDLE t = CreateThread(nullptr, 0, SetClipLater, nullptr, 0, nullptr);
    ASSERT_NE(t, nullptr);
    auto r = RunNeobox("clipboard -m " + Quote(dir) + " -n 1 -i 50", 30000);
    WaitForSingleObject(t, 30000);
    CloseHandle(t);
    NB_EXPECT_OUTPUT(r, "clip-0001.txt");
    EXPECT_EQ(ReadAll(dir + "\\clip-0001.txt"), "neobox history test");
}

// activity writes a CSV header.
TEST(Activity, Csv)
{
    NB_REQUIRE_APPLET("activity");
    NB_EXPECT_OUTPUT(RunNeobox("activity -a -c"), "\"Time\",\"Action\",\"Description\"");
}

// activity refuses a bad option.
TEST(Activity, BadOption)
{
    NB_REQUIRE_APPLET("activity");
    EXPECT_EQ(RunNeobox("activity -d 0").code, 2u);
}

// events reads the System log and writes a CSV header.
TEST(Events, SystemLog)
{
    NB_REQUIRE_APPLET("events");
    auto r = RunNeobox("events -l System -a -c");
    NB_EXPECT_NO_CRASH(r);
    if (r.code == 0)
        EXPECT_NE(r.output.find("\"Time\",\"Log\",\"Type\""), std::string::npos) << r.output;
}

// events refuses a bad option.
TEST(Events, BadOption)
{
    NB_REQUIRE_APPLET("events");
    EXPECT_EQ(RunNeobox("events -h x").code, 2u);
}

// dnscache does not crash. Some systems have no DNS Client service.
TEST(Dnscache, NoCrash)
{
    NB_REQUIRE_APPLET("dnscache");
    auto r = RunNeobox("dnscache -c");
    NB_EXPECT_NO_CRASH(r);
    if (r.code == 0)
        EXPECT_NE(r.output.find("\"Name\",\"Type\",\"TTL\""), std::string::npos) << r.output;
}

// dnscache refuses two filters.
TEST(Dnscache, BadArguments)
{
    NB_REQUIRE_APPLET("dnscache");
    EXPECT_EQ(RunNeobox("dnscache a b").code, 2u);
}

// netlog -t 1 stops after one second.
TEST(Netlog, StopsAfterTime)
{
    NB_REQUIRE_APPLET("netlog");
    auto r = RunNeobox("netlog -t 1 -i 100 -c", 30000);
    NB_EXPECT_OUTPUT(r, "\"Time\",\"Event\"");
}

// netlog refuses an interval that is too short.
TEST(Netlog, BadInterval)
{
    NB_REQUIRE_APPLET("netlog");
    EXPECT_EQ(RunNeobox("netlog -i 1").code, 2u);
}

// opensave shows a file of the OpenSaveMRU key.
TEST(Opensave, TextList)
{
    NB_REQUIRE_APPLET("opensave");
    const char *key = "Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\ComDlg32\\"
                      "OpenSaveMRU\\nbtestext";
    HKEY k;
    ASSERT_EQ(RegCreateKeyExA(HKEY_CURRENT_USER, key, 0, nullptr, 0, KEY_ALL_ACCESS, nullptr, &k,
                              nullptr),
              ERROR_SUCCESS);
    const char path[] = "C:\\neobox-test\\file.nbtestext";
    RegSetValueExA(k, "MRUList", 0, REG_SZ, reinterpret_cast<const BYTE *>("a"), 2);
    RegSetValueExA(k, "a", 0, REG_SZ, reinterpret_cast<const BYTE *>(path), sizeof path);
    RegCloseKey(k);
    auto r = RunNeobox("opensave -c nbtestext");
    RegDeleteKeyA(HKEY_CURRENT_USER, key);
    NB_EXPECT_OUTPUT(r, "file.nbtestext");
    EXPECT_NE(r.output.find("\"nbtestext\""), std::string::npos) << r.output;
}
