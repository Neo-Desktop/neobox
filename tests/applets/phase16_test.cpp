// SPDX-License-Identifier: GPL-3.0-or-later
//
// phase16_test.cpp - Tests of the phase 16 applets: kdriver,
// notmyfault, kmon and dig. The tests do not load the kernel driver.
// They examine the status text and the option checks only. The dig
// tests use a small DNS server on 127.0.0.1 in a thread.

#include <winsock2.h>
#include <windows.h>

#include <gtest/gtest.h>

#include <string>

#include "runner.h"

using nbtest::RunNeobox;

namespace {

/* A DNS server for one query, on a free port of 127.0.0.1. */
struct FakeDns {
    SOCKET s = INVALID_SOCKET; // The listening socket.
    bool tcp = false;          // TCP if true, else UDP.
    bool truncate = false;     // Answer UDP with the TC flag and no records.
    unsigned port = 0;         // The port in host byte order.
    int served = 0;            // Number of answers sent.
};

/*
 * Makes the answer to a query: the question, then an A record and an MX
 * record for the name of the question.
 */
std::string MakeAnswer(const std::string &q, bool truncate)
{
    size_t end = 12;
    while (end < q.size() && q[end] != 0)
        end += static_cast<unsigned char>(q[end]) + 1;
    end += 5;
    std::string a = q.substr(0, 2);
    a += truncate ? std::string("\x83\x80", 2) : std::string("\x81\x80", 2);
    a += std::string("\0\x01\0", 3);
    a += truncate ? '\0' : '\x02';
    a += std::string("\0\0\0\0", 4);
    a += q.substr(12, end - 12);
    if (!truncate) {
        a += std::string("\xC0\x0C\0\x01\0\x01\0\0\x0E\x10\0\x04\xC0\0\x02\x0A", 16);
        a += std::string("\xC0\x0C\0\x0F\0\x01\0\0\x0E\x10\0\x09\0\x0A\x04mail\xC0\x0C", 21);
    }
    return a;
}

/*
 * Receives exactly n bytes from a TCP socket. Returns false on an error.
 */
bool RecvAll(SOCKET c, char *buf, int n)
{
    while (n > 0) {
        int r = recv(c, buf, n, 0);
        if (r <= 0)
            return false;
        buf += r;
        n -= r;
    }
    return true;
}

/*
 * Answers queries until the socket closes. Runs in a thread.
 */
DWORD WINAPI ServeDns(LPVOID param)
{
    FakeDns *f = static_cast<FakeDns *>(param);
    char buf[1024];
    for (;;) {
        if (f->tcp) {
            SOCKET c = accept(f->s, nullptr, nullptr);
            if (c == INVALID_SOCKET)
                return 0;
            char head[2];
            if (RecvAll(c, head, 2)) {
                int n = (static_cast<unsigned char>(head[0]) << 8) | static_cast<unsigned char>(head[1]);
                if (n <= static_cast<int>(sizeof buf) && RecvAll(c, buf, n)) {
                    std::string a = MakeAnswer(std::string(buf, n), false);
                    std::string m;
                    m += static_cast<char>(a.size() >> 8);
                    m += static_cast<char>(a.size() & 0xFF);
                    m += a;
                    send(c, m.data(), static_cast<int>(m.size()), 0);
                    f->served++;
                }
            }
            closesocket(c);
        } else {
            sockaddr_in from = {};
            int flen = sizeof from;
            int n = recvfrom(f->s, buf, sizeof buf, 0, reinterpret_cast<sockaddr *>(&from), &flen);
            if (n <= 0)
                return 0;
            std::string a = MakeAnswer(std::string(buf, n), f->truncate);
            sendto(f->s, a.data(), static_cast<int>(a.size()), 0,
                   reinterpret_cast<sockaddr *>(&from), flen);
            f->served++;
        }
    }
}

/*
 * Starts a fake DNS server, runs dig with args against it, and stops
 * the server. With both, the server answers UDP with TC set and also
 * answers TCP on the same port.
 */
nbtest::RunResult DigTest(const std::string &args, bool tcp, bool both = false)
{
    WSADATA wsa;
    WSAStartup(MAKEWORD(2, 2), &wsa);
    FakeDns u, t;
    sockaddr_in a = {};
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    int len = sizeof a;
    u.tcp = tcp && !both;
    u.truncate = both;
    u.s = socket(AF_INET, u.tcp ? SOCK_STREAM : SOCK_DGRAM, 0);
    bind(u.s, reinterpret_cast<sockaddr *>(&a), sizeof a);
    getsockname(u.s, reinterpret_cast<sockaddr *>(&a), &len);
    if (u.tcp)
        listen(u.s, 4);
    HANDLE th2 = nullptr;
    if (both) {
        t.tcp = true;
        t.s = socket(AF_INET, SOCK_STREAM, 0);
        bind(t.s, reinterpret_cast<sockaddr *>(&a), sizeof a);
        listen(t.s, 4);
        th2 = CreateThread(nullptr, 0, ServeDns, &t, 0, nullptr);
    }
    HANDLE th = CreateThread(nullptr, 0, ServeDns, &u, 0, nullptr);
    auto r = RunNeobox("dig @127.0.0.1 -p " + std::to_string(ntohs(a.sin_port)) +
                           " +time=5 +tries=1 " + args,
                       60000);
    closesocket(u.s);
    WaitForSingleObject(th, 10000);
    CloseHandle(th);
    if (th2 != nullptr) {
        closesocket(t.s);
        WaitForSingleObject(th2, 10000);
        CloseHandle(th2);
    }
    WSACleanup();
    return r;
}

} // namespace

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

// dig shows the header, the question and the records of a UDP answer.
TEST(Dig, Udp)
{
    NB_REQUIRE_APPLET("dig");
    auto r = DigTest("example.com", false);
    EXPECT_EQ(r.code, 0u) << r.output;
    EXPECT_NE(r.output.find("status: NOERROR"), std::string::npos) << r.output;
    EXPECT_NE(r.output.find(";; ANSWER SECTION:"), std::string::npos) << r.output;
    EXPECT_NE(r.output.find("192.0.2.10"), std::string::npos) << r.output;
    EXPECT_NE(r.output.find("10 mail.example.com."), std::string::npos) << r.output;
    EXPECT_NE(r.output.find("(UDP)"), std::string::npos) << r.output;
}

// dig +short shows only the record data.
TEST(Dig, Short)
{
    NB_REQUIRE_APPLET("dig");
    auto r = DigTest("+short example.com", false);
    EXPECT_EQ(r.code, 0u) << r.output;
    EXPECT_EQ(r.output.find("HEADER"), std::string::npos) << r.output;
    EXPECT_NE(r.output.find("192.0.2.10"), std::string::npos) << r.output;
}

// dig +tcp sends the query over TCP.
TEST(Dig, Tcp)
{
    NB_REQUIRE_APPLET("dig");
    auto r = DigTest("+tcp example.com MX", true);
    EXPECT_EQ(r.code, 0u) << r.output;
    EXPECT_NE(r.output.find("(TCP)"), std::string::npos) << r.output;
}

// dig retries over TCP when the UDP answer has the TC flag.
TEST(Dig, TruncatedRetry)
{
    NB_REQUIRE_APPLET("dig");
    auto r = DigTest("example.com", false, true);
    EXPECT_EQ(r.code, 0u) << r.output;
    EXPECT_NE(r.output.find("Truncated, retrying in TCP mode"), std::string::npos) << r.output;
    EXPECT_NE(r.output.find("192.0.2.10"), std::string::npos) << r.output;
}

// dig refuses unknown options and types.
TEST(Dig, BadOptions)
{
    NB_REQUIRE_APPLET("dig");
    EXPECT_EQ(RunNeobox("dig +bogus example.com").code, 2u);
    EXPECT_EQ(RunNeobox("dig -t BOGUS example.com").code, 2u);
    EXPECT_EQ(RunNeobox("dig -x not-an-address").code, 2u);
    EXPECT_EQ(RunNeobox("dig a..b").code, 2u);
}
