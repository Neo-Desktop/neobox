// SPDX-License-Identifier: GPL-3.0-or-later
//
// taskmgr_test.cpp - Test of the task manager window. It needs a
// desktop, thus it operates only if the environment variable
// NEOBOX_TEST_GUI is set (CI sets it under Xvfb).

#include <gtest/gtest.h>

#include <cstdlib>

#include "runner.h"

// The self test shows each page and closes the window with exit code 0.
TEST(Taskmgr, SelfTest)
{
    NB_REQUIRE_APPLET("taskmgr");
    if (std::getenv("NEOBOX_TEST_GUI") == nullptr)
        GTEST_SKIP() << "set NEOBOX_TEST_GUI to test the window";
    auto r = nbtest::RunNeobox("taskmgr -selftest 8", 120000);
    NB_EXPECT_NO_CRASH(r);
    EXPECT_EQ(r.code, 0u) << r.output;
}

// The App history page opens, and the self test (which also turns the
// efficiency mode on and off) closes it with exit code 0.
TEST(Taskmgr, AppHistoryPage)
{
    NB_REQUIRE_APPLET("taskmgr");
    if (std::getenv("NEOBOX_TEST_GUI") == nullptr)
        GTEST_SKIP() << "set NEOBOX_TEST_GUI to test the window";
    auto r = nbtest::RunNeobox("taskmgr -page apphistory -selftest 3", 120000);
    NB_EXPECT_NO_CRASH(r);
    EXPECT_EQ(r.code, 0u) << r.output;
}
