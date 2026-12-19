// SPDX-License-Identifier: GPL-3.0-or-later
//
// phase15_test.cpp - Tests of the phase 15 applets: cpustres,
// testlimit, bwtest, adexplorer, disk2vhd and the hot key mode of
// desktops.

#include <winsock2.h>
#include <windows.h>

#include <gtest/gtest.h>

#include <cstdio>
#include <string>

#include "runner.h"

using nbtest::MakeTempDir;
using nbtest::Quote;
using nbtest::RunNeobox;
using nbtest::WriteFileBytes;

namespace {

/*
 * Returns a TCP port on 127.0.0.1 that is free now, or 0.
 */
unsigned FreePort()
{
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0)
        return 0;
    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    sockaddr_in a = {};
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    unsigned port = 0;
    int len = sizeof a;
    if (s != INVALID_SOCKET && bind(s, reinterpret_cast<sockaddr *>(&a), sizeof a) == 0 &&
        getsockname(s, reinterpret_cast<sockaddr *>(&a), &len) == 0)
        port = ntohs(a.sin_port);
    if (s != INVALID_SOCKET)
        closesocket(s);
    WSACleanup();
    return port;
}

/* The arguments and the result of a server run in a thread. */
struct ServerRun {
    std::string args;
    nbtest::RunResult result;
};

/*
 * Runs neobox with the arguments of a ServerRun. Runs in a thread.
 */
DWORD WINAPI RunServer(LPVOID param)
{
    ServerRun *s = static_cast<ServerRun *>(param);
    s->result = RunNeobox(s->args, 60000);
    return 0;
}

/*
 * Runs a bwtest server for one test in a thread and the client args
 * against it. Returns the client result; *server gets the server result.
 */
nbtest::RunResult BandwidthTest(const std::string &client_args, nbtest::RunResult *server)
{
    unsigned port = FreePort();
    ServerRun s;
    s.args = "bwtest -s -1 -p " + std::to_string(port);
    HANDLE t = CreateThread(nullptr, 0, RunServer, &s, 0, nullptr);
    nbtest::RunResult r;
    for (int i = 0; i < 20; i++) {
        Sleep(500);
        r = RunNeobox("bwtest -p " + std::to_string(port) + " " + client_args, 60000);
        if (r.code == 0)
            break;
    }
    WaitForSingleObject(t, 60000);
    CloseHandle(t);
    *server = s.result;
    return r;
}

/*
 * Reads n bytes at offset of a file into a string.
 */
std::string ReadAt(const std::string &path, long offset, size_t n, int whence = SEEK_SET)
{
    std::string out(n, '\0');
    FILE *f = fopen(path.c_str(), "rb");
    if (f == nullptr)
        return "";
    fseek(f, offset, whence);
    out.resize(fread(&out[0], 1, n, f));
    fclose(f);
    return out;
}

/*
 * Returns the size of a file, or -1.
 */
long long SizeOf(const std::string &path)
{
    WIN32_FILE_ATTRIBUTE_DATA fa;
    if (!GetFileAttributesExA(path.c_str(), GetFileExInfoStandard, &fa))
        return -1;
    return (static_cast<long long>(fa.nFileSizeHigh) << 32) | fa.nFileSizeLow;
}

} // namespace

// cpustres runs two threads for one second and stops.
TEST(Cpustres, Short)
{
    NB_REQUIRE_APPLET("cpustres");
    auto r = RunNeobox("cpustres -t 2 -l 50 -d 1");
    NB_EXPECT_OUTPUT(r, "stopped after");
    EXPECT_NE(r.output.find("2 threads at 50% load"), std::string::npos) << r.output;
}

// cpustres refuses a load of 0.
TEST(Cpustres, BadLoad)
{
    NB_REQUIRE_APPLET("cpustres");
    EXPECT_EQ(RunNeobox("cpustres -l 0").code, 2u);
}

// testlimit makes 100 handles.
TEST(Testlimit, Handles)
{
    NB_REQUIRE_APPLET("testlimit");
    NB_EXPECT_OUTPUT(RunNeobox("testlimit -h -c 100"), "100 handles");
}

// testlimit commits 4 blocks of 2 MB.
TEST(Testlimit, Memory)
{
    NB_REQUIRE_APPLET("testlimit");
    NB_EXPECT_OUTPUT(RunNeobox("testlimit -d 2 -c 4"), "8 MB committed and used");
}

// testlimit makes threads and GDI objects.
TEST(Testlimit, ThreadsAndGdi)
{
    NB_REQUIRE_APPLET("testlimit");
    NB_EXPECT_OUTPUT(RunNeobox("testlimit -t -c 20"), "20 threads");
    NB_EXPECT_OUTPUT(RunNeobox("testlimit -g -c 20"), "20 GDI objects");
}

// testlimit needs one kind, and -p needs -c.
TEST(Testlimit, BadOptions)
{
    NB_REQUIRE_APPLET("testlimit");
    EXPECT_EQ(RunNeobox("testlimit").code, 2u);
    EXPECT_EQ(RunNeobox("testlimit -h -t").code, 2u);
    EXPECT_EQ(RunNeobox("testlimit -p").code, 2u);
}

// bwtest sends 1 MB to a server on this computer.
TEST(Bwtest, Send)
{
    NB_REQUIRE_APPLET("bwtest");
    nbtest::RunResult server;
    auto r = BandwidthTest("-n 1M 127.0.0.1", &server);
    NB_EXPECT_OUTPUT(r, "Sent 1,048,576 bytes");
    EXPECT_NE(server.output.find("Received 1,048,576 bytes"), std::string::npos) << server.output;
}

// bwtest -r receives 512 KB from the server.
TEST(Bwtest, Receive)
{
    NB_REQUIRE_APPLET("bwtest");
    nbtest::RunResult server;
    auto r = BandwidthTest("-r -n 512K -l 4K 127.0.0.1", &server);
    NB_EXPECT_OUTPUT(r, "Received 524,288 bytes");
}

// bwtest needs a host, and refuses a bad size.
TEST(Bwtest, BadArguments)
{
    NB_REQUIRE_APPLET("bwtest");
    EXPECT_EQ(RunNeobox("bwtest").code, 2u);
    EXPECT_EQ(RunNeobox("bwtest -n x 127.0.0.1").code, 2u);
}

// adexplorer does not crash when there is no directory.
TEST(Adexplorer, NoCrash)
{
    NB_REQUIRE_APPLET("adexplorer");
    NB_EXPECT_NO_CRASH(RunNeobox("adexplorer -r", 60000));
}

// adexplorer refuses two scopes.
TEST(Adexplorer, BadOptions)
{
    NB_REQUIRE_APPLET("adexplorer");
    EXPECT_EQ(RunNeobox("adexplorer -o -t").code, 2u);
}

// disk2vhd makes a dynamic VHD of an image file: the footer is at the
// start and at the end.
TEST(Disk2vhd, DynamicFromImage)
{
    NB_REQUIRE_APPLET("disk2vhd");
    std::string dir = MakeTempDir();
    std::string img(5 * 1024 * 1024, '\0');
    img[3 * 1024 * 1024] = 'x';
    ASSERT_TRUE(WriteFileBytes(dir + "disk.img", img.data(), img.size()));
    auto r = RunNeobox("disk2vhd -q " + Quote(dir + "disk.img") + " " + Quote(dir + "d.vhd"));
    NB_EXPECT_OUTPUT(r, "dynamic VHD");
    EXPECT_NE(r.output.find("1 of 3 blocks stored"), std::string::npos) << r.output;
    EXPECT_EQ(ReadAt(dir + "d.vhd", 0, 8), "conectix");
    EXPECT_EQ(ReadAt(dir + "d.vhd", 512, 8), "cxsparse");
    EXPECT_EQ(ReadAt(dir + "d.vhd", -512, 8, SEEK_END), "conectix");
    // The file exists now: a second run without -o fails.
    EXPECT_EQ(RunNeobox("disk2vhd -q " + Quote(dir + "disk.img") + " " + Quote(dir + "d.vhd")).code,
              1u);
}

// disk2vhd -f makes a fixed VHD: the data, then the footer.
TEST(Disk2vhd, Fixed)
{
    NB_REQUIRE_APPLET("disk2vhd");
    std::string dir = MakeTempDir();
    std::string img(1024 * 1024, 'a');
    ASSERT_TRUE(WriteFileBytes(dir + "disk.img", img.data(), img.size()));
    auto r = RunNeobox("disk2vhd -f -q " + Quote(dir + "disk.img") + " " + Quote(dir + "f.vhd"));
    NB_EXPECT_OUTPUT(r, "fixed VHD");
    EXPECT_EQ(SizeOf(dir + "f.vhd"), 1024 * 1024 + 512);
    EXPECT_EQ(ReadAt(dir + "f.vhd", 0, 4), "aaaa");
    EXPECT_EQ(ReadAt(dir + "f.vhd", -512, 8, SEEK_END), "conectix");
}

// disk2vhd needs a source and a file.
TEST(Disk2vhd, BadArguments)
{
    NB_REQUIRE_APPLET("disk2vhd");
    EXPECT_EQ(RunNeobox("disk2vhd x.img").code, 2u);
}

// desktops -q gives exit code 1 when the hot key mode does not run, and
// -h with -q is not permitted.
TEST(Desktops, HotKeyOptions)
{
    NB_REQUIRE_APPLET("desktops");
    auto r = RunNeobox("desktops -q");
    NB_EXPECT_NO_CRASH(r);
    EXPECT_EQ(r.code, 1u) << r.output;
    EXPECT_EQ(RunNeobox("desktops -h -q").code, 2u);
    EXPECT_EQ(RunNeobox("desktops -x").code, 2u);
}
