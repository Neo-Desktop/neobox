// SPDX-License-Identifier: GPL-3.0-or-later
//
// phase8_test.cpp - Tests of the phase 8 applets (dbgview and
// accessenum) and of the window mode (-gui).
//
// The window tests need a desktop. They operate only if the environment
// variable NEOBOX_TEST_GUI is set (CI sets it under Xvfb).

#include <windows.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdlib>
#include <string>

#include "runner.h"

using nbtest::Quote;
using nbtest::RunNeobox;

#ifndef NB_TEST_GUI_BUILT
#define NB_TEST_GUI_BUILT 0
#endif

namespace {

/* Data of the thread that writes debug output. */
struct DebugWriter {
    volatile LONG stop; // Set to 1 to stop the thread.
};

/*
 * Writes a debug message with a known text every 100 ms. Stops when
 * the test sets the stop flag.
 */
DWORD WINAPI WriteDebugOutput(LPVOID param)
{
    DebugWriter *w = static_cast<DebugWriter *>(param);
    while (InterlockedCompareExchange(const_cast<LONG *>(&w->stop), 0, 0) == 0) {
        OutputDebugStringA("nbtest-dbgview-marker\n");
        Sleep(100);
    }
    return 0;
}

/*
 * Skips the test if there is no desktop for windows, or if the build
 * has no window mode.
 */
#define NB_REQUIRE_GUI()                                                                   \
    do {                                                                                   \
        if (!NB_TEST_GUI_BUILT)                                                            \
            GTEST_SKIP() << "the build has no window mode";                                \
        if (std::getenv("NEOBOX_TEST_GUI") == nullptr)                                     \
            GTEST_SKIP() << "set NEOBOX_TEST_GUI to test the window";                      \
    } while (0)

} // namespace

// dbgview gets the debug output of this program.
TEST(Dbgview, CapturesOutput)
{
    NB_REQUIRE_APPLET("dbgview");
    DebugWriter w = {0};
    HANDLE t = CreateThread(nullptr, 0, WriteDebugOutput, &w, 0, nullptr);
    ASSERT_NE(t, nullptr);
    auto r = RunNeobox("dbgview -t 3 -p " + std::to_string(GetCurrentProcessId()) +
                       " nbtest-dbgview");
    InterlockedExchange(const_cast<LONG *>(&w.stop), 1);
    WaitForSingleObject(t, INFINITE);
    CloseHandle(t);
    NB_EXPECT_OUTPUT(r, "nbtest-dbgview-marker");
}

// dbgview stops after the given number of messages.
TEST(Dbgview, StopsAfterCount)
{
    NB_REQUIRE_APPLET("dbgview");
    DebugWriter w = {0};
    HANDLE t = CreateThread(nullptr, 0, WriteDebugOutput, &w, 0, nullptr);
    ASSERT_NE(t, nullptr);
    auto r = RunNeobox("dbgview -n 2 -t 20 nbtest-dbgview", 30000);
    InterlockedExchange(const_cast<LONG *>(&w.stop), 1);
    WaitForSingleObject(t, INFINITE);
    CloseHandle(t);
    NB_EXPECT_NO_CRASH(r);
    EXPECT_FALSE(r.timed_out);
    EXPECT_EQ(r.code, 0u) << r.output;
}

// A bad option gives the usage text and exit code 2.
TEST(Dbgview, BadOption)
{
    NB_REQUIRE_APPLET("dbgview");
    auto r = RunNeobox("dbgview -z");
    NB_EXPECT_NO_CRASH(r);
    EXPECT_EQ(r.code, 2u) << r.output;
}

// accessenum shows the start folder, with its accounts, in CSV.
TEST(Accessenum, FolderCsv)
{
    NB_REQUIRE_APPLET("accessenum");
    std::string dir = nbtest::MakeTempDir();
    CreateDirectoryA((dir + "sub").c_str(), nullptr);
    std::string path = dir.substr(0, dir.size() - 1);
    auto r = RunNeobox("accessenum -c " + Quote(path));
    NB_EXPECT_NO_CRASH(r);
    NB_EXPECT_OUTPUT(r, "\"Path\",\"Read\",\"Write\",\"Deny\"");
    EXPECT_NE(r.output.find(path), std::string::npos) << r.output;
}

// accessenum reads the permissions of a registry key.
TEST(Accessenum, RegistryKey)
{
    NB_REQUIRE_APPLET("accessenum");
    auto r = RunNeobox("accessenum -k -d 0 HKCU\\Software");
    NB_EXPECT_NO_CRASH(r);
    NB_EXPECT_OUTPUT(r, "Software");
}

// accessenum without a path gives the usage text.
TEST(Accessenum, NoPath)
{
    NB_REQUIRE_APPLET("accessenum");
    auto r = RunNeobox("accessenum");
    NB_EXPECT_NO_CRASH(r);
    EXPECT_EQ(r.code, 2u) << r.output;
}

// Without the window mode, -gui gives a clear error.
TEST(Gui, NotBuilt)
{
    NB_REQUIRE_APPLET("ver");
    if (NB_TEST_GUI_BUILT)
        GTEST_SKIP() << "the build has the window mode";
    auto r = RunNeobox("ver -gui");
    EXPECT_EQ(r.code, 1u) << r.output;
    EXPECT_NE(r.output.find("no window mode"), std::string::npos) << r.output;
}

// An applet with CSV output shows a list with columns and rows.
TEST(Gui, ListView)
{
    NB_REQUIRE_APPLET("assoc");
    NB_REQUIRE_GUI();
    auto r = RunNeobox("assoc --gui-selftest", 90000);
    NB_EXPECT_NO_CRASH(r);
    NB_EXPECT_OUTPUT(r, "gui: applet=assoc view=list");
    EXPECT_EQ(r.output.find("columns=0 "), std::string::npos) << r.output;
    EXPECT_EQ(r.output.find("rows=0 "), std::string::npos) << r.output;
}

// An applet with text output shows text.
TEST(Gui, TextView)
{
    NB_REQUIRE_APPLET("uptime");
    NB_REQUIRE_GUI();
    auto r = RunNeobox("uptime --gui-selftest", 90000);
    NB_EXPECT_NO_CRASH(r);
    NB_EXPECT_OUTPUT(r, "gui: applet=uptime view=text");
    EXPECT_EQ(r.output.find("text=0 "), std::string::npos) << r.output;
}

// The other arguments are the start options of the window.
TEST(Gui, StartOptions)
{
    NB_REQUIRE_APPLET("hex2dec");
    NB_REQUIRE_GUI();
    auto r = RunNeobox("hex2dec --gui-selftest 255", 90000);
    NB_EXPECT_NO_CRASH(r);
    NB_EXPECT_OUTPUT(r, "gui: applet=hex2dec view=text");
    EXPECT_NE(r.output.find("exit=0"), std::string::npos) << r.output;
}

// The springboard with a pipe for its output stays in console mode,
// also without arguments.
TEST(Gui, SpringboardWithPipeUsesConsoleMode)
{
    NB_REQUIRE_APPLET("uptime");
    if (!NB_TEST_SPRINGBOARDS)
        GTEST_SKIP() << "the build has no springboards";
    auto r = nbtest::RunProgram(NB_TEST_SPRINGBOARD_PREFIX "uptime.exe", "");
    NB_EXPECT_NO_CRASH(r);
    EXPECT_EQ(r.code, 0u) << r.output;
    EXPECT_FALSE(r.output.empty());
}

namespace {

/* Data of the thread that makes a file after a short time. */
struct DelayedFile {
    std::string path; // The file to make.
};

/*
 * Waits one second, then makes the file. watchdir must see it.
 */
DWORD WINAPI MakeFileLater(LPVOID param)
{
    const DelayedFile *d = static_cast<const DelayedFile *>(param);
    Sleep(1000);
    nbtest::WriteFileBytes(d->path, "x", 1);
    return 0;
}

} // namespace

// windows shows the header and a count.
TEST(Windows, ListsWindows)
{
    NB_REQUIRE_APPLET("windows");
    auto r = RunNeobox("windows -a");
    NB_EXPECT_NO_CRASH(r);
    NB_EXPECT_OUTPUT(r, " windows");
}

// windows writes CSV with all columns.
TEST(Windows, Csv)
{
    NB_REQUIRE_APPLET("windows");
    auto r = RunNeobox("windows -a -k -c");
    NB_EXPECT_OUTPUT(r, "\"Handle\",\"Level\",\"Title\",\"Class\",\"PID\"");
}

// fonts finds at least one font family.
TEST(Fonts, Families)
{
    NB_REQUIRE_APPLET("fonts");
    auto r = RunNeobox("fonts -c");
    NB_EXPECT_OUTPUT(r, "\"Family\",\"Full name\"");
    EXPECT_GT(std::count(r.output.begin(), r.output.end(), '\n'), 1) << r.output;
}

// fonts -f reads the font files from the registry.
TEST(Fonts, Files)
{
    NB_REQUIRE_APPLET("fonts");
    auto r = RunNeobox("fonts -f");
    NB_EXPECT_NO_CRASH(r);
    EXPECT_NE(r.output.find("Name"), std::string::npos) << r.output;
}

// folders shows the Windows folder.
TEST(Folders, WindowsFolder)
{
    NB_REQUIRE_APPLET("folders");
    auto r = RunNeobox("folders -c windows");
    NB_EXPECT_OUTPUT(r, "\"Windows\",\"0x0024\"");
}

// folders -o with an unknown name fails.
TEST(Folders, UnknownName)
{
    NB_REQUIRE_APPLET("folders");
    auto r = RunNeobox("folders -o nosuchfolder");
    NB_EXPECT_NO_CRASH(r);
    EXPECT_EQ(r.code, 1u) << r.output;
}

// drives shows the system drive as a fixed drive.
TEST(Drives, SystemDrive)
{
    NB_REQUIRE_APPLET("drives");
    char dir[MAX_PATH];
    GetWindowsDirectoryA(dir, sizeof dir);
    std::string drive(dir, 2);
    auto r = RunNeobox("drives -c");
    NB_EXPECT_OUTPUT(r, "\"" + drive + "\",\"Fixed\"");
}

// findfiles finds files by pattern, size and contents.
TEST(Findfiles, PatternSizeText)
{
    NB_REQUIRE_APPLET("findfiles");
    std::string dir = nbtest::MakeTempDir();
    CreateDirectoryA((dir + "sub").c_str(), nullptr);
    nbtest::WriteFileBytes(dir + "a.txt", "hello world", 11);
    nbtest::WriteFileBytes(dir + "sub\\b.txt", "nothing here", 12);
    nbtest::WriteFileBytes(dir + "sub\\c.log", "HELLO again", 11);
    std::string root = dir.substr(0, dir.size() - 1);

    auto r = RunNeobox("findfiles -c " + Quote(root) + " *.txt");
    NB_EXPECT_OUTPUT(r, "a.txt");
    EXPECT_NE(r.output.find("b.txt"), std::string::npos) << r.output;
    EXPECT_EQ(r.output.find("c.log"), std::string::npos) << r.output;

    r = RunNeobox("findfiles -n " + Quote(root) + " *.txt");
    NB_EXPECT_OUTPUT(r, "a.txt");
    EXPECT_EQ(r.output.find("b.txt"), std::string::npos) << r.output;

    r = RunNeobox("findfiles -t hello " + Quote(root));
    NB_EXPECT_OUTPUT(r, "a.txt");
    EXPECT_NE(r.output.find("c.log"), std::string::npos) << r.output;
    EXPECT_EQ(r.output.find("b.txt"), std::string::npos) << r.output;

    r = RunNeobox("findfiles -m 12 " + Quote(root));
    NB_EXPECT_OUTPUT(r, "b.txt");
    EXPECT_EQ(r.output.find("a.txt"), std::string::npos) << r.output;
}

// findfiles returns 1 if it finds nothing.
TEST(Findfiles, NoMatch)
{
    NB_REQUIRE_APPLET("findfiles");
    std::string dir = nbtest::MakeTempDir();
    auto r = RunNeobox("findfiles " + Quote(dir.substr(0, dir.size() - 1)) + " *.none");
    NB_EXPECT_NO_CRASH(r);
    EXPECT_EQ(r.code, 1u) << r.output;
}

// watchdir sees a new file in the folder.
TEST(Watchdir, SeesNewFile)
{
    NB_REQUIRE_APPLET("watchdir");
    std::string dir = nbtest::MakeTempDir();
    DelayedFile d{dir + "new.txt"};
    HANDLE t = CreateThread(nullptr, 0, MakeFileLater, &d, 0, nullptr);
    ASSERT_NE(t, nullptr);
    auto r = RunNeobox("watchdir -c -t 5 -n 1 " + Quote(dir.substr(0, dir.size() - 1)), 30000);
    WaitForSingleObject(t, INFINITE);
    CloseHandle(t);
    NB_EXPECT_OUTPUT(r, "\"Time\",\"Action\",\"File\"");
    EXPECT_NE(r.output.find("new.txt"), std::string::npos) << r.output;
}
