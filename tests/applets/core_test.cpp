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

// "--version" shows the version of the build.
TEST(Core, Version)
{
    auto r = RunNeobox("--version");
    NB_EXPECT_NO_CRASH(r);
    EXPECT_EQ(r.code, 0u);
    EXPECT_EQ(r.output.rfind("neobox " NB_TEST_VERSION, 0), 0u) << r.output;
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

namespace {

/*
 * Returns the file name of the springboard of an applet, with the
 * prefix of the build, for example "nbps.exe".
 */
std::string Springboard(const char *applet)
{
    return std::string(NB_TEST_SPRINGBOARD_PREFIX) + applet + ".exe";
}

} // namespace

// The springboard has the prefix of the build in its name.
TEST(Springboard, HasPrefix)
{
    NB_REQUIRE_APPLET("ps");
    if (!NB_TEST_SPRINGBOARDS)
        GTEST_SKIP() << "the build has no springboards (NEOBOX_SPRINGBOARDS=OFF)";
    EXPECT_TRUE(nbtest::FileExists(nbtest::ProgramDir() + Springboard("ps")))
        << Springboard("ps");
}

// A springboard starts neobox.exe with its applet and the arguments.
TEST(Springboard, PassesAppletAndArguments)
{
    NB_REQUIRE_APPLET("ps");
    if (!NB_TEST_SPRINGBOARDS)
        GTEST_SKIP() << "the build has no springboards (NEOBOX_SPRINGBOARDS=OFF)";
    NB_EXPECT_OUTPUT(RunProgram(Springboard("ps"), "-t"), "Process tree");
}

// A springboard returns the exit code of the applet.
TEST(Springboard, ReturnsExitCode)
{
    NB_REQUIRE_APPLET("kill");
    if (!NB_TEST_SPRINGBOARDS)
        GTEST_SKIP() << "the build has no springboards (NEOBOX_SPRINGBOARDS=OFF)";
    auto r = RunProgram(Springboard("kill"), "no-such-process-neobox");
    NB_EXPECT_NO_CRASH(r);
    EXPECT_NE(r.code, 0u) << r.output;
}
