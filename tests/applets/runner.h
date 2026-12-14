// SPDX-License-Identifier: GPL-3.0-or-later
//
// runner.h - Starts neobox.exe or a springboard and collects its output
// for the applet tests.

#ifndef NEOBOX_TESTS_RUNNER_H
#define NEOBOX_TESTS_RUNNER_H

#include <windows.h>

#include <string>
#include <vector>

namespace nbtest {

/* Result of one program run. */
struct RunResult {
    DWORD code = 0;       // Exit code of the program.
    bool timed_out = false; // True if the program did not stop in time.
    std::string output;   // Standard output and standard error together.
};

/*
 * Returns the directory of the test program, with a final backslash.
 * neobox.exe and the springboards are in the same directory.
 */
std::string ProgramDir();

/*
 * Returns true if the file exists.
 */
bool FileExists(const std::string &path);

/*
 * Starts "neobox.exe ARGS" and returns its exit code and output.
 */
RunResult RunNeobox(const std::string &args, DWORD timeout_ms = 60000);

/*
 * Starts the program PROGRAM (a file name in ProgramDir()) with ARGS
 * and returns its exit code and output.
 */
RunResult RunProgram(const std::string &program, const std::string &args,
                     DWORD timeout_ms = 60000);

/*
 * Returns true if this neobox.exe contains the applet (refer to the
 * NEOBOX_APPLETS build option).
 */
bool HasApplet(const std::string &name);

/*
 * Returns true if the exit code is an exception code, for example an
 * access violation (0xC0000005). An applet must never crash.
 */
bool IsCrash(DWORD code);

/*
 * Makes a new empty directory for test files and returns its path, with
 * a final backslash.
 */
std::string MakeTempDir();

/*
 * Writes size bytes of data to the file path. Returns true on success.
 */
bool WriteFileBytes(const std::string &path, const void *data, size_t size);

/*
 * Puts a path in double quotes for a command line.
 */
std::string Quote(const std::string &path);

/*
 * Appends a 16-bit or 32-bit little-endian value to buf.
 */
void AddLe(std::vector<unsigned char> &buf, unsigned long v, int bytes);

/*
 * Appends a StringData entry in UTF-16 (a 16-bit count, then the
 * characters) to buf. The text must be ASCII.
 */
void AddString(std::vector<unsigned char> &buf, const char *text);

/*
 * Makes a shortcut file for the target "C:\nb-test\tool.exe" with a
 * comment, arguments, the hotkey Ctrl+Alt+N and the Minimized run
 * mode.
 */
std::vector<unsigned char> MakeShortcut();

} // namespace nbtest

/*
 * Skips the current test if neobox.exe does not contain the applet.
 */
#define NB_REQUIRE_APPLET(name)                                                    \
    do {                                                                           \
        if (!nbtest::HasApplet(name))                                              \
            GTEST_SKIP() << "the build does not contain the applet " << (name);    \
    } while (0)

/*
 * Checks that the program did not crash and did not time out, and
 * shows its output if it did.
 */
#define NB_EXPECT_NO_CRASH(r)                                                      \
    do {                                                                           \
        EXPECT_FALSE((r).timed_out) << (r).output;                                 \
        EXPECT_FALSE(nbtest::IsCrash((r).code)) << std::hex << (r).code << "\n"    \
                                                << (r).output;                     \
    } while (0)

/*
 * Checks that the program stopped with exit code 0 and that its output
 * contains the text.
 */
#define NB_EXPECT_OUTPUT(r, text)                                                  \
    do {                                                                           \
        EXPECT_EQ((r).code, 0u) << (r).output;                                     \
        EXPECT_NE((r).output.find(text), std::string::npos)                        \
            << "expected \"" << (text) << "\" in:\n"                               \
            << (r).output;                                                         \
    } while (0)

#endif // NEOBOX_TESTS_RUNNER_H
