// SPDX-License-Identifier: GPL-3.0-or-later
//
// phase17_test.cpp - Tests of the phase 17 applets: the PowerToys
// utilities (rename, awake, hosts, envvars, colorpick, ruler,
// lightswitch, imgresize, findmouse) and the downloaders (wget,
// aria2c). The download tests use a small HTTP server on 127.0.0.1 in
// a thread.

#include <winsock2.h>
#include <windows.h>

#include <gtest/gtest.h>

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "lib/nbhash.h"
#include "runner.h"

using nbtest::FileExists;
using nbtest::MakeTempDir;
using nbtest::Quote;
using nbtest::RunNeobox;
using nbtest::WriteFileBytes;

namespace {

/*
 * Reads a whole file into a string. Returns an empty string if a read
 * of the file fails.
 */
std::string ReadAll(const std::string &path)
{
    std::string out;
    FILE *f = fopen(path.c_str(), "rb");
    if (f == nullptr)
        return out;
    char buf[65536];
    size_t n;
    while ((n = fread(buf, 1, sizeof buf, f)) > 0)
        out.append(buf, n);
    fclose(f);
    return out;
}

/*
 * Makes the test data of the HTTP server: size bytes with a pattern
 * that does not repeat at the segment sizes.
 */
std::string TestData(size_t size)
{
    std::string d(size, '\0');
    for (size_t i = 0; i < size; i++)
        d[i] = static_cast<char>((i * 31 + i / 7) & 255);
    return d;
}

/* The state of the test HTTP server. */
struct HttpServer {
    SOCKET listener = INVALID_SOCKET; // The listening socket.
    unsigned port = 0;                // The port in host byte order.
    std::string data;                 // The body of /file.bin.
    HANDLE thread = nullptr;          // The accept thread.
};

/*
 * Sends all bytes of a string on a socket.
 */
void SendAll(SOCKET c, const std::string &s)
{
    size_t sent = 0;
    while (sent < s.size()) {
        int r = send(c, s.data() + sent, static_cast<int>(s.size() - sent), 0);
        if (r <= 0)
            return;
        sent += static_cast<size_t>(r);
    }
}

/* The arguments of one connection thread. */
struct Connection {
    HttpServer *server; // The server.
    SOCKET c;           // The connected socket.
};

/*
 * Answers one HTTP request on a connection, then closes it. Supports
 * Range for /file.bin, a Content-Disposition name for /named, and 404
 * for other paths.
 */
DWORD WINAPI ServeConnection(LPVOID param)
{
    Connection *conn = static_cast<Connection *>(param);
    std::string req;
    char buf[4096];
    while (req.find("\r\n\r\n") == std::string::npos) {
        int n = recv(conn->c, buf, sizeof buf, 0);
        if (n <= 0)
            break;
        req.append(buf, n);
    }
    std::string path;
    size_t sp = req.find(' ');
    if (sp != std::string::npos)
        path = req.substr(sp + 1, req.find(' ', sp + 1) - sp - 1);
    const std::string &data = conn->server->data;
    if (path == "/file.bin") {
        size_t from = 0, to = data.size();
        bool range = false;
        size_t r = req.find("Range: bytes=");
        if (r == std::string::npos)
            r = req.find("range: bytes=");
        if (r != std::string::npos) {
            range = true;
            from = strtoul(req.c_str() + r + 13, nullptr, 10);
            size_t dash = req.find('-', r + 13);
            if (dash != std::string::npos && req[dash + 1] >= '0' && req[dash + 1] <= '9')
                to = strtoul(req.c_str() + dash + 1, nullptr, 10) + 1;
        }
        if (from >= data.size() && range) {
            SendAll(conn->c, "HTTP/1.1 416 Range Not Satisfiable\r\nContent-Length: 0\r\n"
                             "Connection: close\r\n\r\n");
        } else {
            if (to > data.size())
                to = data.size();
            std::string head = range ? "HTTP/1.1 206 Partial Content\r\n" : "HTTP/1.1 200 OK\r\n";
            head += "Content-Length: " + std::to_string(to - from) + "\r\n";
            head += "Accept-Ranges: bytes\r\nContent-Type: application/octet-stream\r\n";
            if (range)
                head += "Content-Range: bytes " + std::to_string(from) + "-" +
                        std::to_string(to - 1) + "/" + std::to_string(data.size()) + "\r\n";
            head += "Connection: close\r\n\r\n";
            SendAll(conn->c, head + data.substr(from, to - from));
        }
    } else if (path == "/named") {
        SendAll(conn->c, "HTTP/1.1 200 OK\r\nContent-Length: 5\r\n"
                         "Content-Disposition: attachment; filename=\"report.txt\"\r\n"
                         "Connection: close\r\n\r\nhello");
    } else {
        SendAll(conn->c, "HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
    }
    shutdown(conn->c, SD_SEND);
    closesocket(conn->c);
    delete conn;
    return 0;
}

/*
 * Accepts connections until the listening socket closes. Each
 * connection gets its own thread.
 */
DWORD WINAPI AcceptLoop(LPVOID param)
{
    HttpServer *s = static_cast<HttpServer *>(param);
    for (;;) {
        SOCKET c = accept(s->listener, nullptr, nullptr);
        if (c == INVALID_SOCKET)
            return 0;
        Connection *conn = new Connection{s, c};
        HANDLE t = CreateThread(nullptr, 0, ServeConnection, conn, 0, nullptr);
        if (t != nullptr)
            CloseHandle(t);
    }
}

/*
 * Starts the HTTP server with 1 MiB of test data. Returns false on an
 * error.
 */
bool StartServer(HttpServer *s)
{
    WSADATA wsa;
    WSAStartup(MAKEWORD(2, 2), &wsa);
    s->data = TestData(1024 * 1024);
    s->listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    sockaddr_in a = {};
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    int len = sizeof a;
    if (bind(s->listener, reinterpret_cast<sockaddr *>(&a), sizeof a) != 0 ||
        getsockname(s->listener, reinterpret_cast<sockaddr *>(&a), &len) != 0 ||
        listen(s->listener, 16) != 0)
        return false;
    s->port = ntohs(a.sin_port);
    s->thread = CreateThread(nullptr, 0, AcceptLoop, s, 0, nullptr);
    return s->thread != nullptr;
}

/*
 * Stops the HTTP server.
 */
void StopServer(HttpServer *s)
{
    closesocket(s->listener);
    WaitForSingleObject(s->thread, 10000);
    CloseHandle(s->thread);
    WSACleanup();
}

/*
 * Gives the URL of a path on the test server.
 */
std::string Url(const HttpServer &s, const char *path)
{
    return "http://127.0.0.1:" + std::to_string(s.port) + path;
}

/*
 * Gives the SHA-256 digest of data as lower-case hexadecimal.
 */
std::string Sha256(const std::string &data)
{
    nb_hash h;
    nb_digest d;
    char hex[72];
    nb_hash_init(&h);
    nb_hash_update(&h, data.data(), data.size());
    nb_hash_final(&h, &d);
    nb_hex(d.sha256, sizeof d.sha256, hex);
    return hex;
}

/*
 * Writes a 24-bit BMP file of w by h pixels with a color gradient.
 */
bool WriteBmp(const std::string &path, int w, int h)
{
    int stride = (w * 3 + 3) & ~3;
    std::vector<unsigned char> buf;
    unsigned size = 54 + static_cast<unsigned>(stride * h);
    nbtest::AddLe(buf, 0x4D42, 2);
    nbtest::AddLe(buf, size, 4);
    nbtest::AddLe(buf, 0, 4);
    nbtest::AddLe(buf, 54, 4);
    nbtest::AddLe(buf, 40, 4);
    nbtest::AddLe(buf, static_cast<unsigned long>(w), 4);
    nbtest::AddLe(buf, static_cast<unsigned long>(h), 4);
    nbtest::AddLe(buf, 1, 2);
    nbtest::AddLe(buf, 24, 2);
    nbtest::AddLe(buf, 0, 4);
    nbtest::AddLe(buf, static_cast<unsigned long>(stride * h), 4);
    for (int i = 0; i < 4; i++)
        nbtest::AddLe(buf, 0, 4);
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            buf.push_back(static_cast<unsigned char>(x * 255 / w));
            buf.push_back(static_cast<unsigned char>(y * 255 / h));
            buf.push_back(128);
        }
        for (int p = w * 3; p < stride; p++)
            buf.push_back(0);
    }
    return WriteFileBytes(path, buf.data(), buf.size());
}

/*
 * Reads the width and the height from the header of a BMP file.
 */
bool BmpSize(const std::string &path, long *w, long *h)
{
    std::string d = ReadAll(path);
    if (d.size() < 26 || d[0] != 'B' || d[1] != 'M')
        return false;
    *w = *reinterpret_cast<const LONG *>(d.data() + 18);
    *h = *reinterpret_cast<const LONG *>(d.data() + 22);
    if (*h < 0)
        *h = -*h;
    return true;
}

} // namespace

// rename shows the new names with -n and does not rename.
TEST(Rename, Preview)
{
    NB_REQUIRE_APPLET("rename");
    std::string dir = MakeTempDir();
    WriteFileBytes(dir + "a1.txt", "x", 1);
    auto r = RunNeobox("rename -n -r \"a(\\d)\" \"b$1\" " + Quote(dir + "*.txt"));
    EXPECT_EQ(r.code, 0u) << r.output;
    EXPECT_NE(r.output.find("-> b1.txt"), std::string::npos) << r.output;
    EXPECT_TRUE(FileExists(dir + "a1.txt"));
}

// rename -y renames with a regular expression group.
TEST(Rename, RegexGroups)
{
    NB_REQUIRE_APPLET("rename");
    std::string dir = MakeTempDir();
    WriteFileBytes(dir + "a1.txt", "x", 1);
    WriteFileBytes(dir + "a2.txt", "x", 1);
    auto r = RunNeobox("rename -y -r \"a(\\d)\" \"b$1\" " + Quote(dir + "*.txt"));
    EXPECT_EQ(r.code, 0u) << r.output;
    EXPECT_TRUE(FileExists(dir + "b1.txt"));
    EXPECT_TRUE(FileExists(dir + "b2.txt"));
    EXPECT_FALSE(FileExists(dir + "a1.txt"));
}

// rename gives each file a counter, and -p name keeps the extension.
TEST(Rename, CounterAndCase)
{
    NB_REQUIRE_APPLET("rename");
    std::string dir = MakeTempDir();
    WriteFileBytes(dir + "photo.jpg", "x", 1);
    auto r = RunNeobox("rename -y -p name -c upper photo \"pic${start=7,padding=3}\" " +
                       Quote(dir + "photo.jpg"));
    EXPECT_EQ(r.code, 0u) << r.output;
    EXPECT_TRUE(FileExists(dir + "PIC007.jpg")) << r.output;
}

// rename refuses a regular expression that is not valid.
TEST(Rename, BadPattern)
{
    NB_REQUIRE_APPLET("rename");
    EXPECT_EQ(RunNeobox("rename -n -r \"(a\" b nothing").code, 2u);
}

// hosts adds, turns off, turns on and removes entries in a test file.
TEST(Hosts, EditFile)
{
    NB_REQUIRE_APPLET("hosts");
    std::string file = MakeTempDir() + "hosts";
    const char text[] = "# comment line\r\n127.0.0.1 localhost\r\n";
    WriteFileBytes(file, text, sizeof text - 1);
    std::string f = "hosts -f " + Quote(file) + " ";
    EXPECT_EQ(RunNeobox(f + "add 10.0.0.5 test.example nb.example -m lab").code, 0u);
    auto r = RunNeobox("hosts -c -f " + Quote(file));
    EXPECT_NE(r.output.find("\"on\",\"10.0.0.5\",\"test.example nb.example\",\"lab\""),
              std::string::npos)
        << r.output;
    EXPECT_EQ(RunNeobox(f + "off test.example").code, 0u);
    r = RunNeobox("hosts -c -f " + Quote(file));
    EXPECT_NE(r.output.find("\"off\",\"10.0.0.5\""), std::string::npos) << r.output;
    EXPECT_EQ(RunNeobox(f + "on nb.example").code, 0u);
    EXPECT_EQ(RunNeobox(f + "del test.example").code, 0u);
    r = RunNeobox("hosts -c -f " + Quote(file));
    EXPECT_NE(r.output.find("\"on\",\"10.0.0.5\",\"nb.example\""), std::string::npos) << r.output;
    EXPECT_NE(ReadAll(file).find("# comment line"), std::string::npos);
    EXPECT_TRUE(FileExists(file + ".neobox-backup"));
    EXPECT_EQ(RunNeobox(f + "add not-an-ip name").code, 2u);
}

// envvars sets, edits and deletes a user variable.
TEST(Envvars, UserVariable)
{
    NB_REQUIRE_APPLET("envvars");
    EXPECT_EQ(RunNeobox("envvars -u set NB_TEST_ENVVARS one").code, 0u);
    auto r = RunNeobox("envvars -u -c");
    EXPECT_NE(r.output.find("\"NB_TEST_ENVVARS\",\"REG_SZ\",\"one\""), std::string::npos)
        << r.output;
    EXPECT_EQ(RunNeobox("envvars -u add NB_TEST_ENVVARS C:\\two").code, 0u);
    EXPECT_EQ(RunNeobox("envvars -u add NB_TEST_ENVVARS C:\\zero -f").code, 0u);
    r = RunNeobox("envvars -u -c");
    EXPECT_NE(r.output.find("\"C:\\zero;one;C:\\two\""), std::string::npos) << r.output;
    EXPECT_EQ(RunNeobox("envvars -u remove NB_TEST_ENVVARS one").code, 0u);
    EXPECT_EQ(RunNeobox("envvars -u del NB_TEST_ENVVARS").code, 0u);
    r = RunNeobox("envvars -u -c");
    EXPECT_EQ(r.output.find("NB_TEST_ENVVARS"), std::string::npos) << r.output;
    EXPECT_EQ(RunNeobox("envvars set A B").code, 2u);
}

// awake refuses incorrect options.
TEST(Awake, BadOptions)
{
    NB_REQUIRE_APPLET("awake");
    EXPECT_EQ(RunNeobox("awake -t 0").code, 2u);
    EXPECT_EQ(RunNeobox("awake -u 25:00").code, 2u);
    EXPECT_EQ(RunNeobox("awake -t 5 -u 10:00").code, 2u);
}

// colorpick converts one color into all formats.
TEST(Colorpick, Convert)
{
    NB_REQUIRE_APPLET("colorpick");
    auto r = RunNeobox("colorpick -r 336699 -n");
    NB_EXPECT_OUTPUT(r, "#336699");
    EXPECT_NE(r.output.find("rgb(51, 102, 153)"), std::string::npos) << r.output;
    EXPECT_NE(r.output.find("hsl(210, 50%, 40%)"), std::string::npos) << r.output;
    EXPECT_NE(r.output.find("hsv(210, 67%, 60%)"), std::string::npos) << r.output;
    EXPECT_NE(r.output.find("cmyk(66%, 33%, 0%, 40%)"), std::string::npos) << r.output;
    EXPECT_NE(r.output.find("3368601"), std::string::npos) << r.output;
}

// colorpick reads a screen pixel.
TEST(Colorpick, Pixel)
{
    NB_REQUIRE_APPLET("colorpick");
    auto r = RunNeobox("colorpick -x 0 -y 0 -n");
    NB_EXPECT_OUTPUT(r, "hex");
}

// ruler measures the spacing at the center of the screen.
TEST(Ruler, Test)
{
    NB_REQUIRE_APPLET("ruler");
    auto r = RunNeobox("ruler -t");
    NB_EXPECT_OUTPUT(r, "ruler: test ok");
}

// lightswitch shows the theme and the sun times.
TEST(Lightswitch, StatusAndSun)
{
    NB_REQUIRE_APPLET("lightswitch");
    NB_EXPECT_OUTPUT(RunNeobox("lightswitch"), " theme");
    NB_EXPECT_OUTPUT(RunNeobox("lightswitch -l 51.5,-0.1 -q"), "Sunrise");
    EXPECT_EQ(RunNeobox("lightswitch -s 07:00").code, 2u);
    EXPECT_EQ(RunNeobox("lightswitch purple").code, 2u);
}

// imgresize makes a smaller BMP with the aspect ratio of the original.
TEST(Imgresize, Bmp)
{
    NB_REQUIRE_APPLET("imgresize");
    std::string dir = MakeTempDir();
    ASSERT_TRUE(WriteBmp(dir + "pic.bmp", 200, 100));
    auto r = RunNeobox("imgresize -w 50 -t bmp " + Quote(dir + "pic.bmp"));
    EXPECT_EQ(r.code, 0u) << r.output;
    long w = 0, h = 0;
    ASSERT_TRUE(BmpSize(dir + "pic (custom).bmp", &w, &h)) << r.output;
    EXPECT_EQ(w, 50);
    EXPECT_EQ(h, 25);
    r = RunNeobox("imgresize -s phone -f fill -n \"%1_%5x%6\" -t bmp " + Quote(dir + "pic.bmp"));
    EXPECT_EQ(r.code, 0u) << r.output;
    ASSERT_TRUE(BmpSize(dir + "pic_320x568.bmp", &w, &h)) << r.output;
    EXPECT_EQ(w, 320);
    EXPECT_EQ(h, 568);
}

// findmouse shows the rings once and stops.
TEST(Findmouse, Once)
{
    NB_REQUIRE_APPLET("findmouse");
    auto r = RunNeobox("findmouse");
    EXPECT_EQ(r.code, 0u) << r.output;
    EXPECT_EQ(RunNeobox("findmouse -x -l").code, 2u);
}

// wget gets a file and the content is correct.
TEST(Wget, Get)
{
    NB_REQUIRE_APPLET("wget");
    HttpServer s;
    ASSERT_TRUE(StartServer(&s));
    std::string out = MakeTempDir() + "got.bin";
    auto r = RunNeobox("wget -q -O " + Quote(out) + " " + Url(s, "/file.bin"));
    EXPECT_EQ(r.code, 0u) << r.output;
    EXPECT_TRUE(ReadAll(out) == s.data);
    StopServer(&s);
}

// wget -c continues a partial file.
TEST(Wget, Continue)
{
    NB_REQUIRE_APPLET("wget");
    HttpServer s;
    ASSERT_TRUE(StartServer(&s));
    std::string out = MakeTempDir() + "part.bin";
    WriteFileBytes(out, s.data.data(), 300000);
    auto r = RunNeobox("wget -c -O " + Quote(out) + " " + Url(s, "/file.bin"));
    EXPECT_EQ(r.code, 0u) << r.output;
    EXPECT_NE(r.output.find("continued"), std::string::npos) << r.output;
    EXPECT_TRUE(ReadAll(out) == s.data);
    StopServer(&s);
}

// wget gives exit code 8 for a 404 answer.
TEST(Wget, NotFound)
{
    NB_REQUIRE_APPLET("wget");
    HttpServer s;
    ASSERT_TRUE(StartServer(&s));
    std::string dir = MakeTempDir();
    auto r = RunNeobox("wget -q -P " + Quote(dir) + " " + Url(s, "/missing"));
    EXPECT_EQ(r.code, 8u) << r.output;
    StopServer(&s);
}

// aria2c gets one file through four connections and checks it.
TEST(Aria2c, Segments)
{
    NB_REQUIRE_APPLET("aria2c");
    HttpServer s;
    ASSERT_TRUE(StartServer(&s));
    std::string dir = MakeTempDir();
    auto r = RunNeobox("aria2c -x 4 -d " + Quote(dir.substr(0, dir.size() - 1)) +
                       " --checksum=sha-256=" + Sha256(s.data) + " " + Url(s, "/file.bin"));
    EXPECT_EQ(r.code, 0u) << r.output;
    EXPECT_NE(r.output.find("Download Results"), std::string::npos) << r.output;
    EXPECT_TRUE(ReadAll(dir + "file.bin") == s.data);
    StopServer(&s);
}

// aria2c uses the Content-Disposition name and gets two files at once.
TEST(Aria2c, ManyFiles)
{
    NB_REQUIRE_APPLET("aria2c");
    HttpServer s;
    ASSERT_TRUE(StartServer(&s));
    std::string dir = MakeTempDir();
    auto r = RunNeobox("aria2c -j 2 -d " + Quote(dir.substr(0, dir.size() - 1)) + " " +
                       Url(s, "/named") + " " + Url(s, "/file.bin"));
    EXPECT_EQ(r.code, 0u) << r.output;
    EXPECT_EQ(ReadAll(dir + "report.txt"), "hello");
    EXPECT_TRUE(ReadAll(dir + "file.bin") == s.data);
    StopServer(&s);
}

// aria2c gives exit code 1 when the checksum does not agree.
TEST(Aria2c, BadChecksum)
{
    NB_REQUIRE_APPLET("aria2c");
    HttpServer s;
    ASSERT_TRUE(StartServer(&s));
    std::string dir = MakeTempDir();
    auto r = RunNeobox("aria2c -q -d " + Quote(dir.substr(0, dir.size() - 1)) +
                       " --checksum=md5=00000000000000000000000000000000 " +
                       Url(s, "/file.bin"));
    EXPECT_EQ(r.code, 1u) << r.output;
    StopServer(&s);
}

// The downloaders refuse incorrect options.
TEST(Downloaders, BadOptions)
{
    NB_REQUIRE_APPLET("wget");
    EXPECT_EQ(RunNeobox("wget").code, 2u);
    EXPECT_EQ(RunNeobox("wget --bogus http://example.com/").code, 2u);
    EXPECT_EQ(RunNeobox("aria2c -x 99 http://example.com/").code, 2u);
    EXPECT_EQ(RunNeobox("aria2c --checksum=md5=12 http://example.com/").code, 2u);
}
