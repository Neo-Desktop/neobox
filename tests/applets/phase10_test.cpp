// SPDX-License-Identifier: GPL-3.0-or-later
//
// phase10_test.cpp - Tests of the phase 10 applets: wakeonlan,
// clipboard, volumeid, sound and desktops.

#include <winsock2.h>
#include <windows.h>

#include <gtest/gtest.h>

#include <cstring>
#include <string>

#include "runner.h"

using nbtest::RunNeobox;

namespace {

/* The UDP port that the wakeonlan test listens on. */
const unsigned short kWolPort = 40009;

} // namespace

// wakeonlan refuses a MAC address with the wrong number of digits.
TEST(Wakeonlan, BadMac)
{
    NB_REQUIRE_APPLET("wakeonlan");
    auto r = RunNeobox("wakeonlan 00-11-22-33-44");
    EXPECT_EQ(r.code, 2u) << r.output;
}

// wakeonlan sends a correct magic packet to the loopback address.
TEST(Wakeonlan, SendsPacket)
{
    NB_REQUIRE_APPLET("wakeonlan");
    WSADATA wsa;
    ASSERT_EQ(WSAStartup(MAKEWORD(2, 2), &wsa), 0);
    SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    ASSERT_NE(s, INVALID_SOCKET);
    sockaddr_in addr;
    memset(&addr, 0, sizeof addr);
    addr.sin_family = AF_INET;
    addr.sin_port = htons(kWolPort);
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    ASSERT_EQ(bind(s, reinterpret_cast<sockaddr *>(&addr), sizeof addr), 0);
    DWORD timeout = 5000;
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char *>(&timeout),
               sizeof timeout);

    auto r = RunNeobox("wakeonlan -b 127.0.0.1 -p " + std::to_string(kWolPort) +
                       " 00:11:22:aa:bb:cc");
    NB_EXPECT_OUTPUT(r, "Sent a magic packet to 00-11-22-AA-BB-CC");

    unsigned char buf[256];
    int got = recv(s, reinterpret_cast<char *>(buf), sizeof buf, 0);
    closesocket(s);
    WSACleanup();
    ASSERT_EQ(got, 102);
    const unsigned char mac[6] = {0x00, 0x11, 0x22, 0xAA, 0xBB, 0xCC};
    for (int i = 0; i < 6; i++)
        EXPECT_EQ(buf[i], 0xFF);
    for (int i = 0; i < 16; i++)
        EXPECT_EQ(memcmp(buf + 6 + i * 6, mac, 6), 0) << "copy " << i;
}

// clipboard puts text on the clipboard and reads it back.
TEST(Clipboard, SetAndRead)
{
    NB_REQUIRE_APPLET("clipboard");
    auto set = RunNeobox("clipboard -s \"neobox clip test\"");
    ASSERT_EQ(set.code, 0u) << set.output;
    auto text = RunNeobox("clipboard -t");
    NB_EXPECT_OUTPUT(text, "neobox clip test");
    auto list = RunNeobox("clipboard -c");
    NB_EXPECT_OUTPUT(list, "\"CF_TEXT\"");
}

// clipboard refuses two modes together.
TEST(Clipboard, BadOptions)
{
    NB_REQUIRE_APPLET("clipboard");
    auto r = RunNeobox("clipboard -t -e");
    EXPECT_EQ(r.code, 2u) << r.output;
}

// volumeid shows the volume of the system drive.
TEST(Volumeid, ListsSystemDrive)
{
    NB_REQUIRE_APPLET("volumeid");
    char dir[MAX_PATH];
    GetWindowsDirectoryA(dir, sizeof dir);
    std::string drive = std::string("\"") + dir[0] + ":\"";
    auto r = RunNeobox("volumeid -c");
    NB_EXPECT_OUTPUT(r, "\"Drive\",\"Label\",\"File System\",\"Serial\"");
    EXPECT_NE(r.output.find(drive), std::string::npos) << r.output;
}

// volumeid refuses a serial number that is not 8 hexadecimal digits.
TEST(Volumeid, BadSerial)
{
    NB_REQUIRE_APPLET("volumeid");
    auto r = RunNeobox("volumeid C: 12345");
    EXPECT_EQ(r.code, 2u) << r.output;
}

// sound lists the mixer lines, or tells that there is no mixer.
TEST(Sound, ListNoCrash)
{
    NB_REQUIRE_APPLET("sound");
    auto r = RunNeobox("sound -c");
    NB_EXPECT_NO_CRASH(r);
    if (r.code == 0)
        EXPECT_NE(r.output.find("\"Device\",\"Device Name\",\"Line\""), std::string::npos)
            << r.output;
    else
        EXPECT_NE(r.output.find("no mixer device"), std::string::npos) << r.output;
}

// sound needs a line for -v.
TEST(Sound, VolumeNeedsLine)
{
    NB_REQUIRE_APPLET("sound");
    auto r = RunNeobox("sound -v 50");
    EXPECT_EQ(r.code, 2u) << r.output;
}

// desktops shows the desktop of this program.
TEST(Desktops, ListsDefault)
{
    NB_REQUIRE_APPLET("desktops");
    auto r = RunNeobox("desktops -c");
    NB_EXPECT_OUTPUT(r, "\"Window Station\",\"Desktop\",\"State\"");
    EXPECT_NE(r.output.find("current"), std::string::npos) << r.output;
}

// desktops refuses -k without -n.
TEST(Desktops, KeepNeedsNew)
{
    NB_REQUIRE_APPLET("desktops");
    auto r = RunNeobox("desktops -k");
    EXPECT_EQ(r.code, 2u) << r.output;
}
