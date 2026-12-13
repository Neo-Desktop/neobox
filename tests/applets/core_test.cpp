// SPDX-License-Identifier: GPL-3.0-or-later
//
// core_test.cpp - Tests of the dispatcher, the small applets and the
// springboards.

#include <gtest/gtest.h>

#include "runner.h"

using nbtest::RunNeobox;
using nbtest::RunProgram;

// "list" shows the applets of the build.
TEST(Core, ListShowsApplets)
{
    auto r = RunNeobox("list");
    NB_EXPECT_OUTPUT(r, "list");
}

// Without arguments, neobox shows how to use it.
TEST(Core, NoArgumentsShowsUsage)
{
    auto r = RunNeobox("");
    NB_EXPECT_NO_CRASH(r);
    EXPECT_NE(r.output.find("neobox list"), std::string::npos) << r.output;
}

// An unknown applet gives an error and a nonzero exit code.
TEST(Core, UnknownAppletFails)
{
    auto r = RunNeobox("no-such-applet");
    NB_EXPECT_NO_CRASH(r);
    EXPECT_NE(r.code, 0u);
    EXPECT_NE(r.output.find("applet not found"), std::string::npos) << r.output;
}

// "ver" shows the Windows version.
TEST(Core, Ver)
{
    NB_REQUIRE_APPLET("ver");
    NB_EXPECT_OUTPUT(RunNeobox("ver"), "Version");
}

// "uptime" shows the time since Windows started.
TEST(Core, Uptime)
{
    NB_REQUIRE_APPLET("uptime");
    NB_EXPECT_OUTPUT(RunNeobox("uptime"), "up ");
}

// A springboard starts neobox.exe with its applet and the arguments.
TEST(Springboard, PassesAppletAndArguments)
{
    NB_REQUIRE_APPLET("ps");
    if (!nbtest::FileExists(nbtest::ProgramDir() + "ps.exe"))
        GTEST_SKIP() << "the build has no springboards, or they have a prefix";
    NB_EXPECT_OUTPUT(RunProgram("ps.exe", "-t"), "Process tree");
}

// A springboard returns the exit code of the applet.
TEST(Springboard, ReturnsExitCode)
{
    NB_REQUIRE_APPLET("kill");
    if (!nbtest::FileExists(nbtest::ProgramDir() + "kill.exe"))
        GTEST_SKIP() << "the build has no springboards, or they have a prefix";
    auto r = RunProgram("kill.exe", "no-such-process-neobox");
    NB_EXPECT_NO_CRASH(r);
    EXPECT_NE(r.code, 0u) << r.output;
}
