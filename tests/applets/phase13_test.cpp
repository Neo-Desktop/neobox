// SPDX-License-Identifier: GPL-3.0-or-later
//
// phase13_test.cpp - Tests of the phase 13 applets (Linux style): cat,
// dd, top, watch, tree, which, uname, nc, lsblk, lsusb and lspci.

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
 * Returns the size of a file in bytes, or -1 if the file does not exist.
 */
long long FileSize(const std::string &path)
{
    WIN32_FILE_ATTRIBUTE_DATA fa;
    if (!GetFileAttributesExA(path.c_str(), GetFileExInfoStandard, &fa))
        return -1;
    return (static_cast<long long>(fa.nFileSizeHigh) << 32) | fa.nFileSizeLow;
}

/* Fixture with a TCP listener on 127.0.0.1 that a thread serves. */
class NcTest : public ::testing::Test {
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
        ASSERT_EQ(bind(sock_, reinterpret_cast<sockaddr *>(&addr), sizeof addr), 0);
        ASSERT_EQ(listen(sock_, SOMAXCONN), 0);
        int len = sizeof addr;
        ASSERT_EQ(getsockname(sock_, reinterpret_cast<sockaddr *>(&addr), &len), 0);
        port_ = ntohs(addr.sin_port);
    }

    /*
     * Stops the server thread, closes the listener and stops Winsock.
     */
    void TearDown() override
    {
        if (sock_ != INVALID_SOCKET)
            closesocket(sock_);
        if (thread_ != nullptr) {
            WaitForSingleObject(thread_, 10000);
            CloseHandle(thread_);
        }
        WSACleanup();
    }

    /*
     * Accepts one connection, sends a greeting and closes the
     * connection. Runs in the server thread.
     */
    static DWORD WINAPI Serve(LPVOID param)
    {
        NcTest *t = static_cast<NcTest *>(param);
        SOCKET c = accept(t->sock_, nullptr, nullptr);
        if (c == INVALID_SOCKET)
            return 1;
        const char text[] = "hello from the server\n";
        send(c, text, sizeof text - 1, 0);
        shutdown(c, 1 /* SD_SEND */);
        char buf[256];
        while (recv(c, buf, sizeof buf, 0) > 0) {
        }
        closesocket(c);
        return 0;
    }

    /*
     * Starts the server thread.
     */
    void StartServer() { thread_ = CreateThread(nullptr, 0, Serve, this, 0, nullptr); }

    SOCKET sock_ = INVALID_SOCKET; // The listener.
    unsigned port_ = 0;            // Its port.
    HANDLE thread_ = nullptr;      // The server thread.
};

} // namespace

// cat -n writes the lines of a file with their numbers.
TEST(Cat, Numbers)
{
    NB_REQUIRE_APPLET("cat");
    std::string path = MakeTempDir() + "a.txt";
    const char text[] = "first\nsecond\n";
    ASSERT_TRUE(WriteFileBytes(path, text, sizeof text - 1));
    auto r = RunNeobox("cat -n " + Quote(path));
    NB_EXPECT_OUTPUT(r, "     1\tfirst");
    EXPECT_NE(r.output.find("     2\tsecond"), std::string::npos) << r.output;
}

// cat of two files writes them one after the other.
TEST(Cat, Joins)
{
    NB_REQUIRE_APPLET("cat");
    std::string dir = MakeTempDir();
    ASSERT_TRUE(WriteFileBytes(dir + "a.txt", "one-", 4));
    ASSERT_TRUE(WriteFileBytes(dir + "b.txt", "two", 3));
    NB_EXPECT_OUTPUT(RunNeobox("cat " + Quote(dir + "a.txt") + " " + Quote(dir + "b.txt")),
                     "one-two");
}

// cat accepts a Linux device name as a file.
TEST(Cat, DevNull)
{
    NB_REQUIRE_APPLET("cat");
    auto r = RunNeobox("cat /dev/null");
    EXPECT_EQ(r.code, 0u) << r.output;
    EXPECT_TRUE(r.output.empty()) << r.output;
}

// cat of a file that does not exist gives exit code 1.
TEST(Cat, MissingFile)
{
    NB_REQUIRE_APPLET("cat");
    auto r = RunNeobox("cat " + Quote(MakeTempDir() + "none.txt"));
    EXPECT_EQ(r.code, 1u) << r.output;
    EXPECT_NE(r.output.find("cat:"), std::string::npos) << r.output;
}

// dd copies 4 blocks of /dev/zero into a file.
TEST(Dd, ZeroToFile)
{
    NB_REQUIRE_APPLET("dd");
    std::string path = MakeTempDir() + "zero.bin";
    auto r = RunNeobox("dd if=/dev/zero of=" + Quote(path) + " bs=1k count=4");
    NB_EXPECT_OUTPUT(r, "4+0 records in");
    EXPECT_NE(r.output.find("4096 bytes"), std::string::npos) << r.output;
    EXPECT_EQ(FileSize(path), 4096);
}

// dd with skip and count copies a part of a file.
TEST(Dd, SkipAndCount)
{
    NB_REQUIRE_APPLET("dd");
    std::string dir = MakeTempDir();
    ASSERT_TRUE(WriteFileBytes(dir + "in.txt", "0123456789", 10));
    auto r = RunNeobox("dd if=" + Quote(dir + "in.txt") + " of=" + Quote(dir + "out.txt") +
                       " bs=2 skip=1 count=3 status=none");
    EXPECT_EQ(r.code, 0u) << r.output;
    FILE *f = fopen((dir + "out.txt").c_str(), "rb");
    ASSERT_NE(f, nullptr);
    char buf[16] = {0};
    size_t got = fread(buf, 1, sizeof buf - 1, f);
    fclose(f);
    EXPECT_EQ(std::string(buf, got), "234567");
}

// dd refuses an unknown operand.
TEST(Dd, BadOperand)
{
    NB_REQUIRE_APPLET("dd");
    EXPECT_EQ(RunNeobox("dd foo=bar").code, 2u);
}

// uname -s writes the kernel name.
TEST(Uname, KernelName)
{
    NB_REQUIRE_APPLET("uname");
    auto r = RunNeobox("uname -s");
    NB_EXPECT_OUTPUT(r, "Windows_");
}

// uname -a writes all items on one line.
TEST(Uname, All)
{
    NB_REQUIRE_APPLET("uname");
    auto r = RunNeobox("uname -a");
    NB_EXPECT_OUTPUT(r, "Windows");
}

// which finds cmd.exe in the PATH.
TEST(Which, FindsCmd)
{
    NB_REQUIRE_APPLET("which");
    auto r = RunNeobox("which cmd");
    NB_EXPECT_OUTPUT(r, "cmd");
}

// which of a name that does not exist gives exit code 1.
TEST(Which, NotFound)
{
    NB_REQUIRE_APPLET("which");
    EXPECT_EQ(RunNeobox("which no-such-program-xyz").code, 1u);
}

// tree shows a folder and counts its items.
TEST(Tree, Counts)
{
    NB_REQUIRE_APPLET("tree");
    std::string dir = MakeTempDir();
    ASSERT_TRUE(CreateDirectoryA((dir + "sub").c_str(), nullptr));
    ASSERT_TRUE(WriteFileBytes(dir + "a.txt", "x", 1));
    auto r = RunNeobox("tree " + Quote(dir.substr(0, dir.size() - 1)));
    NB_EXPECT_OUTPUT(r, "1 directory, 1 file");
    EXPECT_NE(r.output.find("-- a.txt"), std::string::npos) << r.output;
    EXPECT_NE(r.output.find("-- sub"), std::string::npos) << r.output;
}

// watch -c 1 runs the command one time and stops.
TEST(Watch, OneRun)
{
    NB_REQUIRE_APPLET("watch");
    NB_REQUIRE_APPLET("uname");
    auto r = RunNeobox("watch -t -b -c 1 uname");
    NB_EXPECT_OUTPUT(r, "Windows_");
}

// watch without a command shows the usage.
TEST(Watch, NeedsCommand)
{
    NB_REQUIRE_APPLET("watch");
    EXPECT_EQ(RunNeobox("watch").code, 2u);
}

// top -b -n 1 writes one list of processes.
TEST(Top, Batch)
{
    NB_REQUIRE_APPLET("top");
    auto r = RunNeobox("top -b -n 1");
    NB_EXPECT_OUTPUT(r, "PID");
    EXPECT_NE(r.output.find("top - "), std::string::npos) << r.output;
}

// top refuses a bad sort key.
TEST(Top, BadSort)
{
    NB_REQUIRE_APPLET("top");
    EXPECT_EQ(RunNeobox("top -b -n 1 -o nothing").code, 2u);
}

// nc -z finds the open port of the listener.
TEST_F(NcTest, ScanOpenPort)
{
    NB_REQUIRE_APPLET("nc");
    auto r = RunNeobox("nc -z -v -w 5 127.0.0.1 " + std::to_string(port_));
    NB_EXPECT_OUTPUT(r, "succeeded");
}

// nc receives the data of the server until the server closes.
TEST_F(NcTest, ReceivesData)
{
    NB_REQUIRE_APPLET("nc");
    StartServer();
    auto r = RunNeobox("nc -w 10 127.0.0.1 " + std::to_string(port_), 30000);
    NB_EXPECT_NO_CRASH(r);
    EXPECT_NE(r.output.find("hello from the server"), std::string::npos) << r.output;
}

// nc without a port shows the usage.
TEST(Nc, BadArguments)
{
    NB_REQUIRE_APPLET("nc");
    EXPECT_EQ(RunNeobox("nc 127.0.0.1").code, 2u);
}

// lsblk -c writes a CSV header, or a clear error if it cannot read
// the disks.
TEST(Lsblk, Csv)
{
    NB_REQUIRE_APPLET("lsblk");
    auto r = RunNeobox("lsblk -c");
    NB_EXPECT_NO_CRASH(r);
    if (r.code == 0)
        EXPECT_NE(r.output.find("\"Name\",\"Size\",\"Type\""), std::string::npos) << r.output;
}

// lsusb -c writes a CSV header.
TEST(Lsusb, Csv)
{
    NB_REQUIRE_APPLET("lsusb");
    NB_EXPECT_OUTPUT(RunNeobox("lsusb -c"), "\"Bus\",\"Device\",\"ID\"");
}

// lsusb refuses a bad device ID.
TEST(Lsusb, BadFilter)
{
    NB_REQUIRE_APPLET("lsusb");
    EXPECT_EQ(RunNeobox("lsusb -d xyz").code, 2u);
}

// lspci -c writes a CSV header.
TEST(Lspci, Csv)
{
    NB_REQUIRE_APPLET("lspci");
    NB_EXPECT_OUTPUT(RunNeobox("lspci -c"), "\"Slot\",\"Class\"");
}

// lspci -n does not crash.
TEST(Lspci, Numeric)
{
    NB_REQUIRE_APPLET("lspci");
    NB_EXPECT_NO_CRASH(RunNeobox("lspci -n -v"));
}
