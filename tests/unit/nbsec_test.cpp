// SPDX-License-Identifier: GPL-3.0-or-later
//
// nbsec_test.cpp - Unit tests for src/lib/nbsec.cpp. The SID functions
// need the NT family; on Windows 9x the tests are skipped.

#include <gtest/gtest.h>

#include <string>

#include "lib/nbsec.h"
#include "lib/nbutil.h"

namespace {

/*
 * Returns true if Windows is of the NT family. Windows 9x has no SIDs.
 */
bool IsNt()
{
    return nb_os_version()->platform == VER_PLATFORM_WIN32_NT;
}

/*
 * Converts text to a SID and back. Returns the result text, or
 * "(null)" if the conversion failed.
 */
std::string RoundTrip(const char *text)
{
    PSID sid = nb_string_to_sid(text);
    if (sid == nullptr)
        return "(null)";
    char buf[256];
    BOOL ok = nb_sid_to_string(sid, buf, sizeof buf);
    nb_free(sid);
    return ok ? buf : "(failed)";
}

} // namespace

// SID text converts to a SID and back without change.
TEST(Sid, RoundTripWellKnown)
{
    if (!IsNt())
        GTEST_SKIP() << "Windows 9x has no SIDs";
    EXPECT_EQ(RoundTrip("S-1-5-18"), "S-1-5-18");
    EXPECT_EQ(RoundTrip("S-1-5-32-544"), "S-1-5-32-544");
    EXPECT_EQ(RoundTrip("S-1-5-21-1004336348-1177238915-682003330-512"),
              "S-1-5-21-1004336348-1177238915-682003330-512");
}

// Incorrect SID text gives NULL.
TEST(Sid, RejectsIncorrectText)
{
    if (!IsNt())
        GTEST_SKIP() << "Windows 9x has no SIDs";
    EXPECT_EQ(nb_string_to_sid("not a sid"), nullptr);
    EXPECT_EQ(nb_string_to_sid("S-1"), nullptr);
    EXPECT_EQ(nb_string_to_sid("S-1-5-x"), nullptr);
}

// The SID of LocalSystem has an account name.
TEST(Sid, LocalSystemHasAName)
{
    if (!IsNt())
        GTEST_SKIP() << "Windows 9x has no SIDs";
    PSID sid = nb_string_to_sid("S-1-5-18");
    ASSERT_NE(sid, nullptr);
    char name[256];
    EXPECT_TRUE(nb_sid_to_name(nullptr, sid, name, sizeof name));
    nb_free(sid);
}
