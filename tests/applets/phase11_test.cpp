// SPDX-License-Identifier: GPL-3.0-or-later
//
// phase11_test.cpp - Tests of the phase 11 applets: netres, arp,
// updates, bluetooth and wmi.

#include <windows.h>

#include <gtest/gtest.h>

#include <string>

#include "runner.h"

using nbtest::RunNeobox;

// netres -m shows the connected resources, or tells that there is no
// network.
TEST(Netres, MappedNoCrash)
{
    NB_REQUIRE_APPLET("netres");
    auto r = RunNeobox("netres -m -c");
    NB_EXPECT_NO_CRASH(r);
    EXPECT_TRUE(r.code == 0u || r.code == 1u) << r.output;
    if (r.code == 0)
        EXPECT_NE(r.output.find("\"Type\",\"Name\",\"Local Name\""), std::string::npos)
            << r.output;
}

// netres refuses a computer name together with -m.
TEST(Netres, BadOptions)
{
    NB_REQUIRE_APPLET("netres");
    auto r = RunNeobox("netres -m \\\\server");
    EXPECT_EQ(r.code, 2u) << r.output;
}

// arp shows the ARP table, or a clear error.
TEST(Arp, TableNoCrash)
{
    NB_REQUIRE_APPLET("arp");
    auto r = RunNeobox("arp -c");
    NB_EXPECT_NO_CRASH(r);
    if (r.code == 0)
        EXPECT_NE(r.output.find("\"Address\",\"MAC Address\",\"Type\""), std::string::npos)
            << r.output;
    else
        EXPECT_NE(r.output.find("arp:"), std::string::npos) << r.output;
}

// arp refuses a range that is too large or not a range.
TEST(Arp, BadRange)
{
    NB_REQUIRE_APPLET("arp");
    EXPECT_EQ(RunNeobox("arp -s 10.0.0.0/8").code, 2u);
    EXPECT_EQ(RunNeobox("arp -s 10.0.0.9-3").code, 2u);
    EXPECT_EQ(RunNeobox("arp -s nothing").code, 2u);
}

// updates finds an update in the Uninstall key, and the filter works.
TEST(Updates, FindsUninstallEntry)
{
    NB_REQUIRE_APPLET("updates");
    const char key[] =
        "SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\neobox-test-KB9876543";
    HKEY hk;
    if (RegCreateKeyExA(HKEY_LOCAL_MACHINE, key, 0, nullptr, 0, KEY_ALL_ACCESS, nullptr, &hk,
                        nullptr) != ERROR_SUCCESS)
        GTEST_SKIP() << "no write access to HKLM";
    const char name[] = "Test update for neobox (KB9876543)";
    RegSetValueExA(hk, "DisplayName", 0, REG_SZ, reinterpret_cast<const BYTE *>(name),
                   sizeof name);
    const char date[] = "20240131";
    RegSetValueExA(hk, "InstallDate", 0, REG_SZ, reinterpret_cast<const BYTE *>(date),
                   sizeof date);
    RegCloseKey(hk);

    auto r = RunNeobox("updates -c KB9876543");
    RegDeleteKeyA(HKEY_LOCAL_MACHINE, key);
    NB_EXPECT_OUTPUT(r, "\"KB9876543\",\"Test update for neobox (KB9876543)\"");
    EXPECT_NE(r.output.find("\"2024-01-31\""), std::string::npos) << r.output;

    auto none = RunNeobox("updates -c no-such-update-xyz");
    EXPECT_EQ(none.code, 0u);
    EXPECT_EQ(none.output.find("KB9876543"), std::string::npos) << none.output;
}

// bluetooth lists the devices, or tells that there is no radio.
TEST(Bluetooth, NoCrash)
{
    NB_REQUIRE_APPLET("bluetooth");
    auto r = RunNeobox("bluetooth -c");
    NB_EXPECT_NO_CRASH(r);
    EXPECT_TRUE(r.code == 0u || r.code == 1u) << r.output;
    EXPECT_NE(r.output.find(r.code == 0 ? "\"Name\",\"Address\"" : "bluetooth:"),
              std::string::npos)
        << r.output;
}

// wmi reads the name of the operating system.
TEST(Wmi, OperatingSystem)
{
    NB_REQUIRE_APPLET("wmi");
    auto r = RunNeobox("wmi -c \"SELECT Caption FROM Win32_OperatingSystem\"");
    NB_EXPECT_OUTPUT(r, "\"Caption\"");
    EXPECT_NE(r.output.find("Windows"), std::string::npos) << r.output;
}

// wmi gives an error for a query that is not WQL. (An unknown class is
// not a good test: Windows gives an error, but Wine gives no objects.)
TEST(Wmi, BadQuery)
{
    NB_REQUIRE_APPLET("wmi");
    auto r = RunNeobox("wmi \"SELEKT * FROM Win32_OperatingSystem\"");
    NB_EXPECT_NO_CRASH(r);
    EXPECT_EQ(r.code, 1u) << r.output;
}

// wmi needs a query.
TEST(Wmi, NeedsQuery)
{
    NB_REQUIRE_APPLET("wmi");
    EXPECT_EQ(RunNeobox("wmi").code, 2u);
}
