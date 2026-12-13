// SPDX-License-Identifier: GPL-3.0-or-later
//
// pstools_test.cpp - Tests of the applets of phase 1 (the PsTools
// functions). Wine does not have all functions that some applets need
// (event logs, account lookups, sessions). For these applets, the tests
// only check that the applet does not crash.

#include <gtest/gtest.h>

#include "runner.h"

using nbtest::RunNeobox;

// "ps" shows the process table.
TEST(Ps, Default)
{
    NB_REQUIRE_APPLET("ps");
    NB_EXPECT_OUTPUT(RunNeobox("ps"), "Process information");
}

// "ps -m" shows the memory columns.
TEST(Ps, Memory)
{
    NB_REQUIRE_APPLET("ps");
    NB_EXPECT_OUTPUT(RunNeobox("ps -m"), "Priv Pk");
}

// "ps -d" shows the threads.
TEST(Ps, Threads)
{
    NB_REQUIRE_APPLET("ps");
    NB_EXPECT_OUTPUT(RunNeobox("ps -d"), "Thread detail");
}

// "ps -t" shows the process tree.
TEST(Ps, Tree)
{
    NB_REQUIRE_APPLET("ps");
    NB_EXPECT_OUTPUT(RunNeobox("ps -t"), "Process tree");
}

// "ps -x" shows processes, threads and memory.
TEST(Ps, All)
{
    NB_REQUIRE_APPLET("ps");
    NB_EXPECT_OUTPUT(RunNeobox("ps -x"), "Cswtch");
}

// "ps NAME" with an unknown name fails.
TEST(Ps, UnknownProcessFails)
{
    NB_REQUIRE_APPLET("ps");
    auto r = RunNeobox("ps no-such-process-neobox");
    NB_EXPECT_NO_CRASH(r);
    EXPECT_NE(r.code, 0u) << r.output;
}

// "info" shows the system information.
TEST(Info, Default)
{
    NB_REQUIRE_APPLET("info");
    NB_EXPECT_OUTPUT(RunNeobox("info"), "Kernel version");
}

// "info -d" shows the volumes.
TEST(Info, Disks)
{
    NB_REQUIRE_APPLET("info");
    NB_EXPECT_OUTPUT(RunNeobox("info -d"), "Volume");
}

// "info -s" shows the installed software.
TEST(Info, Software)
{
    NB_REQUIRE_APPLET("info");
    NB_EXPECT_OUTPUT(RunNeobox("info -s"), "Installed software");
}

// "service query" shows the services.
TEST(Service, Query)
{
    NB_REQUIRE_APPLET("service");
    NB_EXPECT_OUTPUT(RunNeobox("service query"), "SERVICE_NAME");
}

// "service config" shows the configuration of the services.
TEST(Service, Config)
{
    NB_REQUIRE_APPLET("service");
    NB_EXPECT_OUTPUT(RunNeobox("service config"), "BINARY_PATH_NAME");
}

// "kill" with an unknown process fails without a crash.
TEST(Kill, UnknownProcessFails)
{
    NB_REQUIRE_APPLET("kill");
    auto r = RunNeobox("kill no-such-process-neobox");
    NB_EXPECT_NO_CRASH(r);
    EXPECT_NE(r.code, 0u) << r.output;
}

// "suspend" with an unknown process fails without a crash.
TEST(Suspend, UnknownProcessFails)
{
    NB_REQUIRE_APPLET("suspend");
    auto r = RunNeobox("suspend no-such-process-neobox");
    NB_EXPECT_NO_CRASH(r);
    EXPECT_NE(r.code, 0u) << r.output;
}

// "getsid" does not crash.
TEST(Getsid, NoCrash)
{
    NB_REQUIRE_APPLET("getsid");
    NB_EXPECT_NO_CRASH(RunNeobox("getsid"));
}

// "loggedon -l" does not crash.
TEST(Loggedon, NoCrash)
{
    NB_REQUIRE_APPLET("loggedon");
    NB_EXPECT_NO_CRASH(RunNeobox("loggedon -l"));
}

// "loglist" does not crash.
TEST(Loglist, NoCrash)
{
    NB_REQUIRE_APPLET("loglist");
    NB_EXPECT_NO_CRASH(RunNeobox("loglist -n 3 Application"));
}

// "shutdown" without an action shows its usage and does not shut down.
TEST(Shutdown, NoActionShowsUsage)
{
    NB_REQUIRE_APPLET("shutdown");
    auto r = RunNeobox("shutdown");
    NB_EXPECT_NO_CRASH(r);
    EXPECT_NE(r.output.find("Usage"), std::string::npos) << r.output;
}
