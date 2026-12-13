// SPDX-License-Identifier: GPL-3.0-or-later
//
// tools_test.cpp - Tests of the second set of phase 3 applets: whois,
// sdelete, sigcheck, autoruns, shellext, handle and usbview.

#include <winsock2.h>

#include <gtest/gtest.h>

#include <string>
#include <thread>

#include "runner.h"

using nbtest::Quote;
using nbtest::RunNeobox;

namespace {

/*
 * A small WHOIS server on 127.0.0.1 for the tests. It answers each
 * connection with a fixed reply, a given number of times.
 */
class FakeWhois {
public:
    /*
     * Opens the listener and starts the thread that answers count
     * connections with reply.
     */
    FakeWhois(std::string reply, int count) : reply_(std::move(reply))
    {
        WSADATA wsa;
        WSAStartup(MAKEWORD(2, 2), &wsa);
        sock_ = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        sockaddr_in addr = {};
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        bind(sock_, reinterpret_cast<sockaddr *>(&addr), sizeof addr);
        listen(sock_, 4);
        int len = sizeof addr;
        getsockname(sock_, reinterpret_cast<sockaddr *>(&addr), &len);
        port_ = ntohs(addr.sin_port);
        thread_ = std::thread([this, count] { Serve(count); });
    }

    /*
     * Closes the listener and waits for the thread.
     */
    ~FakeWhois()
    {
        closesocket(sock_);
        thread_.join();
        WSACleanup();
    }

    /*
     * Returns "127.0.0.1:port" of the listener.
     */
    std::string Address() const { return "127.0.0.1:" + std::to_string(port_); }

    /*
     * Returns the last query that the server received.
     */
    std::string Query() const { return query_; }

private:
    /*
     * Answers count connections: reads the query line, sends the reply
     * and closes the connection.
     */
    void Serve(int count)
    {
        for (int i = 0; i < count; i++) {
            SOCKET c = accept(sock_, nullptr, nullptr);
            if (c == INVALID_SOCKET)
                return;
            char buf[512];
            int n = recv(c, buf, sizeof buf - 1, 0);
            if (n > 0)
                query_.assign(buf, static_cast<size_t>(n));
            send(c, reply_.data(), static_cast<int>(reply_.size()), 0);
            closesocket(c);
        }
    }

    std::string reply_;            // Reply text.
    std::string query_;            // Last query received.
    SOCKET sock_ = INVALID_SOCKET; // The listener.
    unsigned port_ = 0;            // Its port.
    std::thread thread_;           // The server thread.
};

/* Fixture with an empty test directory. */
class ToolsTest : public ::testing::Test {
protected:
    /*
     * Makes the test directory.
     */
    void SetUp() override { dir_ = nbtest::MakeTempDir(); }

    /*
     * Writes a test file in the test directory and returns its path.
     */
    std::string MakeFile(const std::string &name, const std::string &data)
    {
        std::string path = dir_ + name;
        EXPECT_TRUE(nbtest::WriteFileBytes(path, data.data(), data.size()));
        return path;
    }

    std::string dir_; // Test directory, with a final backslash.
};

} // namespace

// "whois" sends the query line and writes the reply.
TEST(Whois, QueriesServer)
{
    NB_REQUIRE_APPLET("whois");
    FakeWhois server("Domain Name: NEOBOX.TEST\r\nRegistrar: Test\r\n", 1);
    auto r = RunNeobox("whois neobox.test " + server.Address());
    NB_EXPECT_OUTPUT(r, "Domain Name: NEOBOX.TEST");
    EXPECT_EQ(server.Query(), "neobox.test\r\n");
}

// "whois" follows the referral of the first server.
TEST(Whois, FollowsReferral)
{
    NB_REQUIRE_APPLET("whois");
    FakeWhois second("Registrar data from the second server\r\n", 1);
    FakeWhois first("refer: " + second.Address() + "\r\n", 1);
    auto r = RunNeobox("whois neobox.test " + first.Address());
    NB_EXPECT_OUTPUT(r, "Registrar data from the second server");
}

// "whois" to a closed port fails without a crash.
TEST(Whois, ClosedPortFails)
{
    NB_REQUIRE_APPLET("whois");
    auto r = RunNeobox("whois neobox.test 127.0.0.1:9");
    NB_EXPECT_NO_CRASH(r);
    EXPECT_NE(r.code, 0u) << r.output;
}

// "sdelete" overwrites and deletes a file.
TEST_F(ToolsTest, SdeleteFile)
{
    NB_REQUIRE_APPLET("sdelete");
    std::string path = MakeFile("secret.txt", std::string(100000, 'S'));
    auto r = RunNeobox("sdelete -p 3 " + Quote(path));
    NB_EXPECT_OUTPUT(r, "1 file(s) deleted");
    EXPECT_FALSE(nbtest::FileExists(path));
}

// "sdelete -s" deletes a directory tree.
TEST_F(ToolsTest, SdeleteTree)
{
    NB_REQUIRE_APPLET("sdelete");
    std::string tree = dir_ + "tree\\";
    ASSERT_TRUE(CreateDirectoryA(tree.c_str(), nullptr));
    ASSERT_TRUE(CreateDirectoryA((tree + "sub").c_str(), nullptr));
    MakeFile("tree\\a.txt", "aaaa");
    MakeFile("tree\\sub\\b.txt", "bbbb");
    auto r = RunNeobox("sdelete -s " + Quote(dir_ + "tree"));
    NB_EXPECT_OUTPUT(r, "2 file(s) deleted");
    EXPECT_FALSE(nbtest::FileExists(dir_ + "tree"));
}

// "sdelete" does not delete a read-only file without -r.
TEST_F(ToolsTest, SdeleteReadOnly)
{
    NB_REQUIRE_APPLET("sdelete");
    std::string path = MakeFile("ro.txt", "read only");
    SetFileAttributesA(path.c_str(), FILE_ATTRIBUTE_READONLY);
    auto r = RunNeobox("sdelete " + Quote(path));
    NB_EXPECT_NO_CRASH(r);
    EXPECT_NE(r.code, 0u) << r.output;
    EXPECT_TRUE(nbtest::FileExists(path));
    r = RunNeobox("sdelete -r " + Quote(path));
    EXPECT_EQ(r.code, 0u) << r.output;
    EXPECT_FALSE(nbtest::FileExists(path));
}

// "sigcheck -h" writes the known hashes of the text "abc".
TEST_F(ToolsTest, SigcheckHashes)
{
    NB_REQUIRE_APPLET("sigcheck");
    std::string path = MakeFile("abc.txt", "abc");
    auto r = RunNeobox("sigcheck -h " + Quote(path));
    NB_EXPECT_OUTPUT(r, "900150983cd24fb0d6963f7d28e17f72");
    EXPECT_NE(r.output.find("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"),
              std::string::npos)
        << r.output;
    EXPECT_NE(r.output.find("Verified:"), std::string::npos) << r.output;
}

// "sigcheck" shows the machine type of neobox.exe.
TEST(Sigcheck, MachineTypeOfProgram)
{
    NB_REQUIRE_APPLET("sigcheck");
    auto r = RunNeobox("sigcheck -e " + Quote(nbtest::ProgramDir() + "neobox.exe"));
    NB_EXPECT_OUTPUT(r, sizeof(void *) == 8 ? "64-bit" : "32-bit");
}

// "sigcheck -e" skips a file that is not an executable image.
TEST_F(ToolsTest, SigcheckExeOnlySkipsText)
{
    NB_REQUIRE_APPLET("sigcheck");
    std::string path = MakeFile("plain.txt", "not a program");
    NB_EXPECT_OUTPUT(RunNeobox("sigcheck -e " + Quote(path)), "No files agree");
}

// "sigcheck -c" writes CSV.
TEST(Sigcheck, Csv)
{
    NB_REQUIRE_APPLET("sigcheck");
    NB_EXPECT_OUTPUT(RunNeobox("sigcheck -c " + Quote(nbtest::ProgramDir() + "neobox.exe")),
                     "Path,Verified,Date,Publisher");
}

// "autoruns" writes the entries and their count.
TEST(Autoruns, Default)
{
    NB_REQUIRE_APPLET("autoruns");
    NB_EXPECT_OUTPUT(RunNeobox("autoruns"), "entries.");
}

// "autoruns -a -c" writes CSV with the services and drivers.
TEST(Autoruns, AllCsv)
{
    NB_REQUIRE_APPLET("autoruns");
    NB_EXPECT_OUTPUT(RunNeobox("autoruns -a -c"), "Location,Entry,Command,Image Path");
}

namespace {

/*
 * Returns the Task Scheduler 2.0 store as the applet sees it: through
 * Sysnative in a 32-bit process on 64-bit Windows.
 */
std::string TaskStore()
{
    char win[MAX_PATH];
    GetWindowsDirectoryA(win, MAX_PATH);
    typedef BOOL(WINAPI * wow_fn)(HANDLE, PBOOL);
    auto is_wow = reinterpret_cast<wow_fn>(
        reinterpret_cast<void *>(GetProcAddress(GetModuleHandleA("kernel32.dll"), "IsWow64Process")));
    BOOL wow = FALSE;
    if (is_wow != nullptr)
        is_wow(GetCurrentProcess(), &wow);
    if (wow) {
        std::string native = std::string(win) + "\\Sysnative\\Tasks";
        DWORD attr = GetFileAttributesA(native.c_str());
        if (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY))
            return native;
    }
    std::string dir = std::string(win) + "\\System32\\Tasks";
    CreateDirectoryA(dir.c_str(), nullptr);
    return dir;
}

/*
 * Appends a .job file string: a 16-bit count of characters (with the
 * terminating zero), then the UTF-16 characters.
 */
void AppendJobString(std::string &job, const std::string &text)
{
    size_t count = text.size() + 1;
    job += static_cast<char>(count & 0xFF);
    job += static_cast<char>(count >> 8);
    for (size_t i = 0; i < count; i++) {
        job += i < text.size() ? text[i] : '\0';
        job += '\0';
    }
}

} // namespace

// "autoruns" shows a task of the Task Scheduler 2.0 store and its
// command.
TEST(Autoruns, ShowsTaskSchedulerTask)
{
    NB_REQUIRE_APPLET("autoruns");
    std::string dir = TaskStore() + "\\NeoboxTest";
    CreateDirectoryA(dir.c_str(), nullptr);
    std::string path = dir + "\\SampleTask";
    std::string xml =
        "<?xml version=\"1.0\" encoding=\"UTF-16\"?>\r\n"
        "<Task xmlns=\"http://schemas.microsoft.com/windows/2004/02/mit/task\">"
        "<Triggers><LogonTrigger><Enabled>true</Enabled></LogonTrigger></Triggers>"
        "<Settings><Enabled>false</Enabled></Settings>"
        "<Actions><Exec><Command>C:\\nb-test\\tool.exe</Command>"
        "<Arguments>-x &amp; -y</Arguments></Exec></Actions></Task>";
    std::string utf16 = "\xFF\xFE";
    for (char ch : xml) {
        utf16 += ch;
        utf16 += '\0';
    }
    ASSERT_TRUE(nbtest::WriteFileBytes(path, utf16.data(), utf16.size())) << path;
    auto r = RunNeobox("autoruns");
    DeleteFileA(path.c_str());
    RemoveDirectoryA(dir.c_str());
    NB_EXPECT_OUTPUT(r, "\\NeoboxTest\\SampleTask (disabled)");
    EXPECT_NE(r.output.find("C:\\nb-test\\tool.exe -x & -y"), std::string::npos) << r.output;
}

// "autoruns" shows a task of a Task Scheduler 1.0 .job file.
TEST(Autoruns, ShowsJobFile)
{
    NB_REQUIRE_APPLET("autoruns");
    char win[MAX_PATH];
    GetWindowsDirectoryA(win, MAX_PATH);
    std::string dir = std::string(win) + "\\Tasks";
    CreateDirectoryA(dir.c_str(), nullptr);
    std::string path = dir + "\\NeoboxTest.job";
    std::string job(70, '\0');
    job[0] = 1;          // Product version.
    job[2] = 1;          // File version.
    job[20] = 70;        // Offset of the application name.
    AppendJobString(job, "C:\\nb-test\\job.exe");
    AppendJobString(job, "/quiet");
    AppendJobString(job, "C:\\");
    ASSERT_TRUE(nbtest::WriteFileBytes(path, job.data(), job.size())) << path;
    auto r = RunNeobox("autoruns -c");
    DeleteFileA(path.c_str());
    NB_EXPECT_OUTPUT(r, "\"NeoboxTest.job\",\"C:\\nb-test\\job.exe /quiet\"");
}

// "shellext" writes the extensions and their count.
TEST(Shellext, List)
{
    NB_REQUIRE_APPLET("shellext");
    NB_EXPECT_OUTPUT(RunNeobox("shellext"), "shell extensions.");
}

// "shellext -d" refuses text that is not a class ID.
TEST(Shellext, RejectsBadClsid)
{
    NB_REQUIRE_APPLET("shellext");
    auto r = RunNeobox("shellext -d not-a-clsid");
    NB_EXPECT_NO_CRASH(r);
    EXPECT_EQ(r.code, 2u) << r.output;
}

// "handle" finds a file that the test process holds open.
TEST_F(ToolsTest, HandleFindsOpenFile)
{
    NB_REQUIRE_APPLET("handle");
    std::string path = MakeFile("neobox-handle-test.txt", "open");
    HANDLE h = CreateFileA(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                           0, nullptr);
    ASSERT_NE(h, INVALID_HANDLE_VALUE);
    auto r = RunNeobox("handle -p " + std::to_string(GetCurrentProcessId()) +
                       " neobox-handle-test");
    CloseHandle(h);
    NB_EXPECT_OUTPUT(r, "neobox-handle-test.txt");
}

// "handle -s" writes the count of each type.
TEST(Handle, Summary)
{
    NB_REQUIRE_APPLET("handle");
    NB_EXPECT_OUTPUT(RunNeobox("handle -a -s"), "Total handles:");
}

// "usbview" writes the devices and their count.
TEST(Usbview, List)
{
    NB_REQUIRE_APPLET("usbview");
    NB_EXPECT_OUTPUT(RunNeobox("usbview"), "USB devices.");
}

// "usbview -c" writes CSV.
TEST(Usbview, Csv)
{
    NB_REQUIRE_APPLET("usbview");
    NB_EXPECT_OUTPUT(RunNeobox("usbview -c"), "Name,Description,Manufacturer");
}
