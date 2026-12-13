// SPDX-License-Identifier: GPL-3.0-or-later
//
// network_test.cpp - Tests of the network applets: ping and ports. The
// fixture opens a TCP listener on 127.0.0.1, so that the tests need no
// other program.

#include <winsock2.h>

#include <gtest/gtest.h>

#include <vector>

#include "runner.h"

using nbtest::RunNeobox;

namespace {

/*
 * Returns true if the IPv4 TCP table of Windows has a listening row on
 * the port. The test uses GetExtendedTcpTable directly. Thus it can
 * tell a fault of neobox from a TCP table that the system does not
 * fill (for example in some Wine versions).
 */
bool SystemShowsListener(unsigned port)
{
    typedef DWORD(WINAPI * ext_fn)(PVOID, PDWORD, BOOL, ULONG, int, ULONG);
    HMODULE ip = LoadLibraryA("iphlpapi.dll");
    if (ip == nullptr)
        return false;
    auto ext = reinterpret_cast<ext_fn>(
        reinterpret_cast<void *>(GetProcAddress(ip, "GetExtendedTcpTable")));
    if (ext == nullptr)
        return false;
    std::vector<DWORD> buf(4096);
    DWORD size = static_cast<DWORD>(buf.size() * sizeof(DWORD));
    if (ext(buf.data(), &size, FALSE, AF_INET, 5 /* TCP_TABLE_OWNER_PID_ALL */, 0) != 0)
        return false;
    // Rows: state, local address, local port, remote address, remote
    // port, PID (6 DWORDs). The port is in network byte order.
    for (DWORD i = 0; i < buf[0] && 1 + i * 6 + 5 < buf.size(); i++) {
        const DWORD *row = &buf[1 + i * 6];
        if (row[0] == 2 /* LISTEN */ && ntohs(static_cast<u_short>(row[2])) == port)
            return true;
    }
    return false;
}

/* Fixture with a listening TCP socket on 127.0.0.1. */
class NetworkTest : public ::testing::Test {
protected:
    /*
     * Starts Winsock and opens the listener on a free port.
     */
    void SetUp() override
    {
        WSADATA wsa;
        ASSERT_EQ(WSAStartup(MAKEWORD(2, 2), &wsa), 0);
        sock_ = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        ASSERT_NE(sock_, INVALID_SOCKET);
        sockaddr_in addr = {};
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        addr.sin_port = 0;
        ASSERT_EQ(bind(sock_, reinterpret_cast<sockaddr *>(&addr), sizeof addr), 0);
        ASSERT_EQ(listen(sock_, SOMAXCONN), 0);
        int len = sizeof addr;
        ASSERT_EQ(getsockname(sock_, reinterpret_cast<sockaddr *>(&addr), &len), 0);
        port_ = ntohs(addr.sin_port);
    }

    /*
     * Closes the listener and stops Winsock.
     */
    void TearDown() override
    {
        if (sock_ != INVALID_SOCKET)
            closesocket(sock_);
        WSACleanup();
    }

    SOCKET sock_ = INVALID_SOCKET; // The listener.
    unsigned port_ = 0;            // Its port.
};

} // namespace

// "ping" to the listener receives all replies. The listener does not
// accept, but the backlog completes each connection.
TEST_F(NetworkTest, PingTcp)
{
    NB_REQUIRE_APPLET("ping");
    NB_EXPECT_OUTPUT(RunNeobox("ping -n 2 -i 0 127.0.0.1:" + std::to_string(port_)),
                     "Received = 2");
}

// "ping" to a closed port does not crash.
TEST_F(NetworkTest, PingTcpClosedPort)
{
    NB_REQUIRE_APPLET("ping");
    NB_EXPECT_NO_CRASH(RunNeobox("ping -n 1 -i 0 127.0.0.1:9"));
}

// ICMP ping does not crash. Wine needs special rights for ICMP.
TEST_F(NetworkTest, PingIcmp)
{
    NB_REQUIRE_APPLET("ping");
    NB_EXPECT_NO_CRASH(RunNeobox("ping -n 1 -i 0 127.0.0.1"));
}

// "ports -t -l" shows the listener.
TEST_F(NetworkTest, PortsShowsListener)
{
    NB_REQUIRE_APPLET("ports");
    if (!SystemShowsListener(port_))
        GTEST_SKIP() << "GetExtendedTcpTable of this system does not show the listener";
    auto r = RunNeobox("ports -t -l");
    NB_EXPECT_OUTPUT(r, ":" + std::to_string(port_));
    EXPECT_NE(r.output.find("LISTENING"), std::string::npos) << r.output;
}

// "ports -c" writes a CSV header.
TEST_F(NetworkTest, PortsCsv)
{
    NB_REQUIRE_APPLET("ports");
    NB_EXPECT_OUTPUT(RunNeobox("ports -c"), "Protocol,LocalAddress,RemoteAddress");
}
