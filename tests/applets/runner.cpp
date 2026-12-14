// SPDX-License-Identifier: GPL-3.0-or-later
//
// runner.cpp - Starts neobox.exe or a springboard and collects its
// output for the applet tests.

#include "runner.h"

#include <cstdio>
#include <cstring>
#include <set>
#include <vector>

namespace nbtest {

/*
 * Returns the directory of the test program, with a final backslash.
 */
std::string ProgramDir()
{
    char path[MAX_PATH];
    DWORD n = GetModuleFileNameA(nullptr, path, sizeof path);
    std::string dir(path, n);
    size_t slash = dir.find_last_of("\\/");
    return slash == std::string::npos ? std::string(".\\") : dir.substr(0, slash + 1);
}

/*
 * Returns true if the file exists.
 */
bool FileExists(const std::string &path)
{
    return GetFileAttributesA(path.c_str()) != INVALID_FILE_ATTRIBUTES;
}

/*
 * Puts a path in double quotes for a command line. Doubles a final
 * backslash, so that it does not escape the closing quote.
 */
std::string Quote(const std::string &path)
{
    // A backslash before the closing quote would escape the quote (the
    // rules of CommandLineToArgvW and the C runtime). Double it.
    std::string p = path;
    if (!p.empty() && p.back() == '\\')
        p += '\\';
    return "\"" + p + "\"";
}

/*
 * Starts a program in ProgramDir() with its standard output and
 * standard error on one pipe. Reads the pipe until the program closes
 * it, then returns the exit code and the output. Stops the program if
 * it does not finish in timeout_ms.
 */
RunResult RunProgram(const std::string &program, const std::string &args,
                     DWORD timeout_ms)
{
    RunResult r;
    SECURITY_ATTRIBUTES sa = {sizeof sa, nullptr, TRUE};
    HANDLE read_end = nullptr, write_end = nullptr;
    if (!CreatePipe(&read_end, &write_end, &sa, 0)) {
        r.code = GetLastError();
        r.output = "CreatePipe failed";
        return r;
    }
    SetHandleInformation(read_end, HANDLE_FLAG_INHERIT, 0);

    std::string path = ProgramDir() + program;
    std::string cmd = Quote(path) + (args.empty() ? "" : " " + args);
    STARTUPINFOA si;
    ZeroMemory(&si, sizeof si);
    si.cb = sizeof si;
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    si.hStdOutput = write_end;
    si.hStdError = write_end;
    PROCESS_INFORMATION pi;
    ZeroMemory(&pi, sizeof pi);
    if (!CreateProcessA(path.c_str(), &cmd[0], nullptr, nullptr, TRUE, 0, nullptr,
                        nullptr, &si, &pi)) {
        r.code = GetLastError();
        r.output = "CreateProcess failed for " + cmd;
        CloseHandle(read_end);
        CloseHandle(write_end);
        return r;
    }
    // Close our copy of the write end, so that ReadFile ends when the
    // program (and the processes that it started) close theirs.
    CloseHandle(write_end);

    DWORD start = GetTickCount();
    for (;;) {
        DWORD avail = 0;
        if (!PeekNamedPipe(read_end, nullptr, 0, nullptr, &avail, nullptr))
            break; // The pipe is closed: all output is read.
        if (avail > 0) {
            char buf[4096];
            DWORD got = 0;
            if (!ReadFile(read_end, buf, avail < sizeof buf ? avail : sizeof buf, &got,
                          nullptr) ||
                got == 0)
                break;
            r.output.append(buf, got);
            continue;
        }
        if (GetTickCount() - start > timeout_ms) {
            r.timed_out = true;
            TerminateProcess(pi.hProcess, 255);
            break;
        }
        Sleep(10);
    }
    WaitForSingleObject(pi.hProcess, r.timed_out ? 5000 : timeout_ms);
    GetExitCodeProcess(pi.hProcess, &r.code);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    CloseHandle(read_end);
    return r;
}

/*
 * Starts "neobox.exe ARGS" and returns its exit code and output.
 */
RunResult RunNeobox(const std::string &args, DWORD timeout_ms)
{
    return RunProgram("neobox.exe", args, timeout_ms);
}

/*
 * Returns true if "neobox list" shows the applet. The function runs
 * "neobox list" one time and keeps the result.
 */
bool HasApplet(const std::string &name)
{
    static std::set<std::string> applets;
    static bool loaded = false;
    if (!loaded) {
        loaded = true;
        RunResult r = RunNeobox("list");
        size_t pos = 0;
        while (pos < r.output.size()) {
            size_t end = r.output.find('\n', pos);
            if (end == std::string::npos)
                end = r.output.size();
            std::string line = r.output.substr(pos, end - pos);
            size_t sp = line.find(' ');
            if (sp != std::string::npos && sp > 0)
                applets.insert(line.substr(0, sp));
            pos = end + 1;
        }
    }
    return applets.count(name) != 0;
}

/*
 * Returns true if the exit code is an exception code (0xC0000000 and
 * higher), but not the code of Ctrl+C.
 */
bool IsCrash(DWORD code)
{
    return code >= 0xC0000000u && code != 0xC000013Au; // Not Ctrl+C.
}

/*
 * Makes a new empty directory in the temporary directory and returns
 * its path, with a final backslash.
 */
std::string MakeTempDir()
{
    char base[MAX_PATH];
    DWORD n = GetTempPathA(sizeof base, base);
    std::string dir = n > 0 ? std::string(base, n) : std::string(".\\");
    for (unsigned i = 0; i < 1000; i++) {
        char name[64];
        std::snprintf(name, sizeof name, "neobox-test-%lu-%u\\",
                      static_cast<unsigned long>(GetCurrentProcessId()), i);
        std::string path = dir + name;
        if (CreateDirectoryA(path.c_str(), nullptr))
            return path;
    }
    return dir;
}

/*
 * Writes size bytes of data to the file path. Returns true on success.
 */
bool WriteFileBytes(const std::string &path, const void *data, size_t size)
{
    HANDLE h = CreateFileA(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE)
        return false;
    DWORD done = 0;
    BOOL ok = WriteFile(h, data, static_cast<DWORD>(size), &done, nullptr);
    CloseHandle(h);
    return ok && done == size;
}

/*
 * Appends a 16-bit or 32-bit little-endian value to buf.
 */
void AddLe(std::vector<unsigned char> &buf, unsigned long v, int bytes)
{
    for (int i = 0; i < bytes; i++)
        buf.push_back(static_cast<unsigned char>(v >> (8 * i)));
}

/*
 * Appends a StringData entry in UTF-16 (a 16-bit count, then the
 * characters) to buf. The text must be ASCII.
 */
void AddString(std::vector<unsigned char> &buf, const char *text)
{
    size_t n = std::strlen(text);
    AddLe(buf, static_cast<unsigned long>(n), 2);
    for (size_t i = 0; i < n; i++)
        AddLe(buf, static_cast<unsigned char>(text[i]), 2);
}

/*
 * Makes a shortcut file for the target "C:\nb-test\tool.exe" with a
 * comment, arguments, the hotkey Ctrl+Alt+N and the Minimized run
 * mode.
 */
std::vector<unsigned char> MakeShortcut()
{
    std::vector<unsigned char> b;
    const unsigned char clsid[16] = {0x01, 0x14, 0x02, 0, 0, 0, 0, 0,
                                     0xC0, 0,    0,    0, 0, 0, 0, 0x46};
    AddLe(b, 0x4C, 4);
    b.insert(b.end(), clsid, clsid + 16);
    AddLe(b, 0x02 | 0x04 | 0x20 | 0x80, 4); // LinkInfo, name, arguments, Unicode.
    AddLe(b, 0x20, 4);                      // Target attributes.
    for (int i = 0; i < 6; i++)
        AddLe(b, 0, 4); // Creation, access and write times.
    AddLe(b, 12345, 4); // Target size.
    AddLe(b, 0, 4);     // Icon index.
    AddLe(b, 7, 4);     // Minimized.
    AddLe(b, 0x064E, 2); // Ctrl+Alt+N.
    AddLe(b, 0, 2);
    AddLe(b, 0, 4);
    AddLe(b, 0, 4);
    // LinkInfo: header (0x1C bytes), VolumeID (0x11 bytes), base path, suffix.
    const char base[] = "C:\\nb-test\\tool.exe";
    unsigned long vol_off = 0x1C, base_off = vol_off + 0x11;
    unsigned long suffix_off = base_off + sizeof base;
    unsigned long size = suffix_off + 1;
    AddLe(b, size, 4);
    AddLe(b, 0x1C, 4);
    AddLe(b, 1, 4); // VolumeIDAndLocalBasePath.
    AddLe(b, vol_off, 4);
    AddLe(b, base_off, 4);
    AddLe(b, 0, 4);
    AddLe(b, suffix_off, 4);
    AddLe(b, 0x11, 4); // VolumeID size.
    AddLe(b, 3, 4);    // Fixed drive.
    AddLe(b, 0x1234, 4);
    AddLe(b, 0x10, 4); // Label offset.
    AddLe(b, 0, 1);    // Empty label.
    b.insert(b.end(), base, base + sizeof base);
    AddLe(b, 0, 1); // Empty suffix.
    AddString(b, "neobox comment");
    AddString(b, "-x file.txt");
    AddLe(b, 0, 4); // Terminal block.
    return b;
}

} // namespace nbtest
