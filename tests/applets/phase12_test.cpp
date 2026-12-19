// SPDX-License-Identifier: GPL-3.0-or-later
//
// phase12_test.cpp - Tests of the phase 12 applets: bginfo, diskmap,
// pinginfo, systray, sensors, zoomit and fetch.

#include <windows.h>

#include <gtest/gtest.h>

#include <cstdio>
#include <string>

#include "runner.h"

using nbtest::MakeTempDir;
using nbtest::Quote;
using nbtest::RunNeobox;
using nbtest::WriteFileBytes;

// bginfo writes the data of this computer as CSV.
TEST(Bginfo, Csv)
{
    NB_REQUIRE_APPLET("bginfo");
    auto r = RunNeobox("bginfo -c");
    NB_EXPECT_OUTPUT(r, "\"Item\",\"Value\"");
    EXPECT_NE(r.output.find("\"Host Name\""), std::string::npos) << r.output;
    EXPECT_NE(r.output.find("\"Memory\""), std::string::npos) << r.output;
}

// bginfo -w -n saves a correct .bmp file and does not change the
// wallpaper.
TEST(Bginfo, SavesBitmap)
{
    NB_REQUIRE_APPLET("bginfo");
    std::string path = MakeTempDir() + "wall.bmp";
    auto r = RunNeobox("bginfo -w -n -p bl -o " + Quote(path));
    NB_EXPECT_OUTPUT(r, "Saved ");
    FILE *f = fopen(path.c_str(), "rb");
    ASSERT_NE(f, nullptr) << r.output;
    char magic[2] = {0, 0};
    size_t got = fread(magic, 1, 2, f);
    fclose(f);
    EXPECT_EQ(got, 2u);
    EXPECT_EQ(magic[0], 'B');
    EXPECT_EQ(magic[1], 'M');
    EXPECT_EQ(r.output.find("The wallpaper is set"), std::string::npos) << r.output;
}

// bginfo refuses -o without -w.
TEST(Bginfo, OutputNeedsWallpaper)
{
    NB_REQUIRE_APPLET("bginfo");
    EXPECT_EQ(RunNeobox("bginfo -o x.bmp").code, 2u);
}

// diskmap lists the fragments of a file, or the map of its volume.
TEST(Diskmap, FileFragments)
{
    NB_REQUIRE_APPLET("diskmap");
    std::string path = MakeTempDir() + "frag.bin";
    std::string data(256 * 1024, 'x');
    ASSERT_TRUE(WriteFileBytes(path, data.data(), data.size()));
    auto r = RunNeobox("diskmap -c -f " + Quote(path));
    NB_EXPECT_NO_CRASH(r);
    if (r.code == 0)
        EXPECT_NE(r.output.find("\"Fragment\""), std::string::npos) << r.output;
    else
        EXPECT_NE(r.output.find("diskmap:"), std::string::npos) << r.output;
}

// diskmap refuses a drive and -f together.
TEST(Diskmap, BadArguments)
{
    NB_REQUIRE_APPLET("diskmap");
    EXPECT_EQ(RunNeobox("diskmap -f x C:").code, 2u);
    EXPECT_EQ(RunNeobox("diskmap -w 5 C:").code, 2u);
}

// pinginfo pings the loopback address and writes the table.
TEST(Pinginfo, Loopback)
{
    NB_REQUIRE_APPLET("pinginfo");
    auto r = RunNeobox("pinginfo -n 2 -i 0 -c 127.0.0.1 localhost");
    NB_EXPECT_NO_CRASH(r);
    EXPECT_NE(r.output.find("\"Host\",\"Address\",\"Succeeded\""), std::string::npos)
        << r.output;
    EXPECT_NE(r.output.find("\"127.0.0.1\",\"127.0.0.1\""), std::string::npos) << r.output;
}

// pinginfo reads the hosts from a file.
TEST(Pinginfo, HostFile)
{
    NB_REQUIRE_APPLET("pinginfo");
    std::string path = MakeTempDir() + "hosts.txt";
    const char text[] = "# test hosts\r\n127.0.0.1\r\n\r\n";
    ASSERT_TRUE(WriteFileBytes(path, text, sizeof text - 1));
    auto r = RunNeobox("pinginfo -n 1 -c -f " + Quote(path));
    NB_EXPECT_NO_CRASH(r);
    EXPECT_NE(r.output.find("\"127.0.0.1\""), std::string::npos) << r.output;
    EXPECT_EQ(r.output.find("# test"), std::string::npos) << r.output;
}

// pinginfo needs a host.
TEST(Pinginfo, NeedsHost)
{
    NB_REQUIRE_APPLET("pinginfo");
    EXPECT_EQ(RunNeobox("pinginfo -n 1").code, 2u);
}

// systray shows the icons, or tells that it cannot find them.
TEST(Systray, NoCrash)
{
    NB_REQUIRE_APPLET("systray");
    auto r = RunNeobox("systray -c");
    NB_EXPECT_NO_CRASH(r);
    EXPECT_TRUE(r.code == 0u || r.code == 1u) << r.output;
    EXPECT_NE(r.output.find("\"Area\",\"Tooltip\",\"Process\""), std::string::npos) << r.output;
}

// sensors shows the load of the processors and the memory.
TEST(Sensors, Csv)
{
    NB_REQUIRE_APPLET("sensors");
    auto r = RunNeobox("sensors -i 200 -c");
    NB_EXPECT_OUTPUT(r, "\"Sensor\",\"Type\",\"Value\",\"Unit\"");
    EXPECT_NE(r.output.find("\"Physical\",\"load\""), std::string::npos) << r.output;
}

// sensors refuses a measurement time that is too short.
TEST(Sensors, BadInterval)
{
    NB_REQUIRE_APPLET("sensors");
    EXPECT_EQ(RunNeobox("sensors -i 5").code, 2u);
}

// zoomit makes its pictures in memory.
TEST(Zoomit, SelfTest)
{
    NB_REQUIRE_APPLET("zoomit");
    auto r = RunNeobox("zoomit -t");
    NB_EXPECT_OUTPUT(r, "zoomit: test ok");
}

// zoomit refuses two modes together.
TEST(Zoomit, BadOptions)
{
    NB_REQUIRE_APPLET("zoomit");
    EXPECT_EQ(RunNeobox("zoomit -z -d").code, 2u);
    EXPECT_EQ(RunNeobox("zoomit -b 0").code, 2u);
}

// fetch shows the summary without colours.
TEST(Fetch, Summary)
{
    NB_REQUIRE_APPLET("fetch");
    auto r = RunNeobox("fetch -n");
    NB_EXPECT_OUTPUT(r, "OS: ");
    EXPECT_NE(r.output.find("Kernel: Windows"), std::string::npos) << r.output;
    EXPECT_NE(r.output.find("| o o o"), std::string::npos) << r.output;
}

// fetch -l leaves out the logo.
TEST(Fetch, NoLogo)
{
    NB_REQUIRE_APPLET("fetch");
    auto r = RunNeobox("fetch -n -l");
    NB_EXPECT_OUTPUT(r, "Memory: ");
    EXPECT_EQ(r.output.find("| o o o"), std::string::npos) << r.output;
}
