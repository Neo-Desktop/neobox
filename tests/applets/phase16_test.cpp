// SPDX-License-Identifier: GPL-3.0-or-later
//
// phase16_test.cpp - Tests of the phase 16 applets: kdriver,
// notmyfault and kmon. The tests do not load the kernel driver. They
// examine the status text and the option checks only.

#include <windows.h>

#include <gtest/gtest.h>

#include <string>

#include "runner.h"

using nbtest::RunNeobox;

// kdriver without options shows the driver file.
TEST(Kdriver, Status)
{
    NB_REQUIRE_APPLET("kdriver");
    auto r = RunNeobox("kdriver");
    EXPECT_NE(r.output.find("Driver file:"), std::string::npos) << r.output;
}

// kdriver refuses two modes together and an operand.
TEST(Kdriver, BadOptions)
{
    NB_REQUIRE_APPLET("kdriver");
    EXPECT_EQ(RunNeobox("kdriver -l -u").code, 2u);
    EXPECT_EQ(RunNeobox("kdriver extra").code, 2u);
}

// kdriver -t gives an error for a certificate file that does not exist.
TEST(Kdriver, MissingCertificate)
{
    NB_REQUIRE_APPLET("kdriver");
    auto r = RunNeobox("kdriver -t nb-no-such-file.cer");
    EXPECT_EQ(r.code, 1u) << r.output;
}

// notmyfault refuses incorrect options before it opens the driver.
TEST(Notmyfault, BadOptions)
{
    NB_REQUIRE_APPLET("notmyfault");
    EXPECT_EQ(RunNeobox("notmyfault").code, 2u);
    EXPECT_EQ(RunNeobox("notmyfault -c -i").code, 2u);
    EXPECT_EQ(RunNeobox("notmyfault -l other 10").code, 2u);
    EXPECT_EQ(RunNeobox("notmyfault -l paged").code, 2u);
    EXPECT_EQ(RunNeobox("notmyfault -x").code, 2u);
}

// kmon refuses an unknown event letter, a missing value and two filters.
TEST(Kmon, BadOptions)
{
    NB_REQUIRE_APPLET("kmon");
    EXPECT_EQ(RunNeobox("kmon -e x").code, 2u);
    EXPECT_EQ(RunNeobox("kmon -d").code, 2u);
    EXPECT_EQ(RunNeobox("kmon one two").code, 2u);
}
