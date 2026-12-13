// SPDX-License-Identifier: GPL-3.0-or-later
//
// runner.cpp - Starts neobox.exe or a springboard and collects its
// output for the applet tests.

#include "runner.h"

#include <cstdio>
#include <set>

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

} // namespace nbtest
