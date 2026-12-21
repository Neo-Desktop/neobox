// SPDX-License-Identifier: GPL-3.0-or-later
//
// phase18_test.cpp - Tests of the phase 18 applets: the PowerToys
// utilities for windows (zones, workspaces, wincmd ontop), input
// (keymap, accent, shortcuts, mousejump), tools (paste, cmdpal, cnf,
// newplus, peek, regpreview, locksmith) and the screen (powerdisplay,
// textextract, zoomit recording). The tests use the command-line forms
// that need no user input. NEOBOX_CONFIG points the settings files to
// a temporary folder.

#include <windows.h>

#include <gtest/gtest.h>

#include <cstdio>
#include <string>

#include "runner.h"

using nbtest::FileExists;
using nbtest::MakeTempDir;
using nbtest::ProgramDir;
using nbtest::Quote;
using nbtest::RunNeobox;
using nbtest::WriteFileBytes;

namespace {

/*
 * Writes a text file. Returns false if the write fails.
 */
bool WriteText(const std::string &path, const std::string &text)
{
    return WriteFileBytes(path, text.data(), text.size());
}

/*
 * Reads the first bytes of a file. Returns an empty string if a read
 * of the file fails.
 */
std::string ReadHead(const std::string &path, size_t n)
{
    std::string out(n, '\0');
    FILE *f = fopen(path.c_str(), "rb");
    if (f == nullptr)
        return std::string();
    out.resize(fread(&out[0], 1, n, f));
    fclose(f);
    return out;
}

/* Sets NEOBOX_CONFIG to a new temporary folder for one test. */
class ConfigDir {
public:
    /*
     * Makes the folder and sets the variable. The child processes get
     * the variable.
     */
    ConfigDir() : dir_(MakeTempDir())
    {
        std::string d = dir_.substr(0, dir_.size() - 1); // Without the last backslash.
        SetEnvironmentVariableA("NEOBOX_CONFIG", d.c_str());
    }

    /*
     * Removes the variable.
     */
    ~ConfigDir() { SetEnvironmentVariableA("NEOBOX_CONFIG", nullptr); }

    /*
     * Returns the folder, with a final backslash.
     */
    const std::string &dir() const { return dir_; }

private:
    std::string dir_; // The temporary folder.
};

/*
 * Starts "neobox ARGS" without a wait, waits until the window of the
 * resident applet NAME exists, then stops it with "NAME -x". Returns
 * the exit code of the resident process, or 0xFFFFFFFF on a failure.
 */
DWORD StartAndStop(const std::string &name, const std::string &args, std::string *why)
{
    std::string cmd = "\"" + ProgramDir() + "neobox.exe\" " + args;
    std::string cls = "neobox." + name + ".resident";
    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    DWORD code = 0xFFFFFFFF;

    ZeroMemory(&si, sizeof si);
    si.cb = sizeof si;
    if (!CreateProcessA(nullptr, &cmd[0], nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
        *why = "CreateProcess failed";
        return code;
    }
    // Wait for the window of the resident applet, up to 15 seconds.
    for (int i = 0; i < 150 && FindWindowA(cls.c_str(), nullptr) == nullptr; i++) {
        if (WaitForSingleObject(pi.hProcess, 100) == WAIT_OBJECT_0)
            break;
    }
    if (FindWindowA(cls.c_str(), nullptr) == nullptr) {
        *why = "the resident window did not open";
        TerminateProcess(pi.hProcess, 99);
    } else {
        auto r = RunNeobox(name + " -x");
        if (r.code != 0)
            *why = "-x failed: " + r.output;
    }
    if (WaitForSingleObject(pi.hProcess, 15000) != WAIT_OBJECT_0) {
        *why += " (the process did not stop)";
        TerminateProcess(pi.hProcess, 98);
        WaitForSingleObject(pi.hProcess, 5000);
    }
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return code;
}

} // namespace

// zones show gives the rectangles of a grid in a fixed area.
TEST(Zones, ShowGrid)
{
    NB_REQUIRE_APPLET("zones");
    auto r = RunNeobox("zones show -a 0,0,1000,1000 -g 0 grid:2x2");
    NB_EXPECT_OUTPUT(r, "0,0,500,500");
    EXPECT_NE(r.output.find("500,500,1000,1000"), std::string::npos) << r.output;
    NB_EXPECT_OUTPUT(RunNeobox("zones list"), "grid:CxR");
    EXPECT_EQ(RunNeobox("zones show not-a-layout").code, 2u);
    EXPECT_EQ(RunNeobox("zones show").code, 2u);
}

// zones reads a custom layout from zones.ini.
TEST(Zones, CustomLayout)
{
    NB_REQUIRE_APPLET("zones");
    ConfigDir cfg;
    ASSERT_TRUE(WriteText(cfg.dir() + "zones.ini", "[halves]\r\nzone1=0,0,50,100\r\nzone2=50,0,100,100\r\n"));
    auto r = RunNeobox("zones show -a 0,0,1000,1000 -g 0 halves");
    NB_EXPECT_OUTPUT(r, "0,0,500,1000");
    EXPECT_NE(r.output.find("500,0,1000,1000"), std::string::npos) << r.output;
    NB_EXPECT_OUTPUT(RunNeobox("zones list"), "halves");
}

// zones run stays resident and "zones -x" stops it.
TEST(Zones, ResidentStop)
{
    NB_REQUIRE_APPLET("zones");
    std::string why;
    EXPECT_EQ(StartAndStop("zones", "zones run grid:2x2", &why), 0u) << why;
}

// workspaces reads, shows, plans and deletes a saved workspace.
TEST(Workspaces, ShowOpenDelete)
{
    NB_REQUIRE_APPLET("workspaces");
    ConfigDir cfg;
    NB_EXPECT_OUTPUT(RunNeobox("workspaces list"), "There are no workspaces");
    ASSERT_TRUE(WriteText(cfg.dir() + "workspaces.ini",
                          "[demo]\r\nwin1=C:\\nb-test\\none.exe|NbNone|1|10,20,410,320|Demo\r\n"));
    NB_EXPECT_OUTPUT(RunNeobox("workspaces list"), "demo");
    NB_EXPECT_OUTPUT(RunNeobox("workspaces show demo"), "10,20");
    auto r = RunNeobox("workspaces open -n demo");
    NB_EXPECT_OUTPUT(r, "would start");
    EXPECT_EQ(RunNeobox("workspaces delete demo").code, 0u);
    EXPECT_NE(RunNeobox("workspaces show demo").code, 0u);
    EXPECT_EQ(RunNeobox("workspaces").code, 2u);
}

// keymap lists a remap file and shows the Scancode Map without a write.
TEST(Keymap, ListAndDryRun)
{
    NB_REQUIRE_APPLET("keymap");
    std::string dir = MakeTempDir(), file = dir + "keymap.ini";
    ASSERT_TRUE(WriteText(file, "[keys]\r\nCapsLock=Ctrl\r\n[shortcuts]\r\nCtrl+Alt+T=Win+R\r\n"));
    auto r = RunNeobox("keymap -l -f " + Quote(file));
    NB_EXPECT_OUTPUT(r, "key ");
    EXPECT_NE(r.output.find("shortcut "), std::string::npos) << r.output;
    // CapsLock (3A) becomes the left Ctrl key (1D).
    NB_EXPECT_OUTPUT(RunNeobox("keymap -p -n -f " + Quote(file)), "1D 00 3A 00");
    EXPECT_EQ(RunNeobox("keymap -l -f " + Quote(dir + "none.ini")).code, 1u);
}

// accent -l shows the code points of the letters.
TEST(Accent, List)
{
    NB_REQUIRE_APPLET("accent");
    NB_EXPECT_OUTPUT(RunNeobox("accent -l"), "U+00E9"); // e with acute.
    EXPECT_EQ(RunNeobox("accent -k middle").code, 2u);
}

// shortcuts -l -a lists the shortcuts of all Windows versions.
TEST(Shortcuts, List)
{
    NB_REQUIRE_APPLET("shortcuts");
    NB_EXPECT_OUTPUT(RunNeobox("shortcuts -l -a"), "Win+E");
    EXPECT_EQ(RunNeobox("shortcuts -q").code, 2u);
}

// mousejump -p maps a click on the picture to the screens.
TEST(Mousejump, Mapping)
{
    NB_REQUIRE_APPLET("mousejump");
    NB_EXPECT_OUTPUT(RunNeobox("mousejump -p 50,25 100,50 1000,500"), "500,250");
    EXPECT_EQ(RunNeobox("mousejump -p 1,1 0,0 10,10").code, 2u);
}

// paste changes text from a file and writes it to standard output.
TEST(Paste, Modes)
{
    NB_REQUIRE_APPLET("paste");
    std::string dir = MakeTempDir();
    ASSERT_TRUE(WriteText(dir + "a.csv", "name,size\nalpha,1\nbeta,2\n"));
    ASSERT_TRUE(WriteText(dir + "b.txt", "  hello world  \n"));
    NB_EXPECT_OUTPUT(RunNeobox("paste -i " + Quote(dir + "a.csv") + " -o json"), "\"name\": \"alpha\"");
    NB_EXPECT_OUTPUT(RunNeobox("paste -i " + Quote(dir + "b.txt") + " -o upper"), "HELLO WORLD");
    NB_EXPECT_OUTPUT(RunNeobox("paste -i " + Quote(dir + "b.txt") + " -o title"), "Hello World");
    auto r = RunNeobox("paste -i " + Quote(dir + "b.txt") + " -o trim");
    NB_EXPECT_OUTPUT(r, "hello world");
    EXPECT_EQ(r.output.find("  hello"), std::string::npos) << r.output;
    EXPECT_EQ(RunNeobox("paste -o shout").code, 2u);
}

// cmdpal -l finds an applet with a fuzzy search.
TEST(Cmdpal, List)
{
    NB_REQUIRE_APPLET("cmdpal");
    NB_EXPECT_OUTPUT(RunNeobox("cmdpal -l -n 5 tskmgr"), "taskmgr");
}

// cnf gives the neobox applet for a Linux command name.
TEST(Cnf, Suggest)
{
    NB_REQUIRE_APPLET("cnf");
    NB_EXPECT_OUTPUT(RunNeobox("cnf htop"), "top");
    NB_EXPECT_OUTPUT(RunNeobox("cnf -s ps"), "CommandNotFoundAction");
    NB_EXPECT_NO_CRASH(RunNeobox("cnf zzqqxxnothing")); // A package hint can give 0.
}

// newplus copies a template and fills in $PARENT.
TEST(Newplus, NewFromTemplate)
{
    NB_REQUIRE_APPLET("newplus");
    ConfigDir cfg;
    std::string src = MakeTempDir(), target = MakeTempDir();
    ASSERT_TRUE(WriteText(src + "note $PARENT.txt", "template"));
    EXPECT_EQ(RunNeobox("newplus add " + Quote(src + "note $PARENT.txt")).code, 0u);
    NB_EXPECT_OUTPUT(RunNeobox("newplus list"), "note $PARENT.txt");
    std::string folder = target.substr(0, target.size() - 1);
    std::string parent = folder.substr(folder.find_last_of('\\') + 1);
    auto r = RunNeobox("newplus new -d " + Quote(folder) + " \"note $PARENT.txt\"");
    EXPECT_EQ(r.code, 0u) << r.output;
    EXPECT_TRUE(FileExists(target + "note " + parent + ".txt")) << r.output;
    EXPECT_NE(RunNeobox("newplus new nothing-here").code, 0u);
}

// peek -t shows the kind and the content of text, binary and folders.
TEST(Peek, Text)
{
    NB_REQUIRE_APPLET("peek");
    std::string dir = MakeTempDir();
    ASSERT_TRUE(WriteText(dir + "a.txt", "peek text line\r\n"));
    const unsigned char bin[] = {0, 1, 2, 3, 0xfe, 0xff, 0, 7};
    ASSERT_TRUE(WriteFileBytes(dir + "b.bin", bin, sizeof bin));
    auto r = RunNeobox("peek -t " + Quote(dir + "a.txt"));
    NB_EXPECT_OUTPUT(r, "text");
    EXPECT_NE(r.output.find("peek text line"), std::string::npos) << r.output;
    NB_EXPECT_OUTPUT(RunNeobox("peek -t " + Quote(dir + "b.bin")), "hex");
    NB_EXPECT_OUTPUT(RunNeobox("peek -t " + Quote(dir.substr(0, dir.size() - 1))), "folder");
    EXPECT_EQ(RunNeobox("peek -t " + Quote(dir + "missing.txt")).code, 1u);
}

// regpreview shows the marks of a .reg file, then writes it with -w -y.
TEST(Regpreview, PreviewAndWrite)
{
    NB_REQUIRE_APPLET("regpreview");
    std::string dir = MakeTempDir(), file = dir + "t.reg";
    ASSERT_TRUE(WriteText(file, "REGEDIT4\r\n\r\n[HKEY_CURRENT_USER\\Software\\neobox-test\\regpreview]\r\n"
                                "\"Name\"=\"one\"\r\n\"Count\"=dword:00000005\r\n"));
    auto r = RunNeobox("regpreview " + Quote(file));
    NB_EXPECT_OUTPUT(r, "+ ");
    EXPECT_NE(r.output.find("dword:00000005"), std::string::npos) << r.output;
    NB_EXPECT_OUTPUT(RunNeobox("regpreview -w -y " + Quote(file)), "changes");
    r = RunNeobox("regpreview -d " + Quote(file));
    EXPECT_EQ(r.code, 0u) << r.output;
    EXPECT_EQ(r.output.find("dword:00000005"), std::string::npos) << r.output;
    RegDeleteKeyA(HKEY_CURRENT_USER, "Software\\neobox-test\\regpreview");
    RegDeleteKeyA(HKEY_CURRENT_USER, "Software\\neobox-test");
}

// locksmith checks its arguments and stops on a missing path.
TEST(Locksmith, Usage)
{
    NB_REQUIRE_APPLET("locksmith");
    EXPECT_EQ(RunNeobox("locksmith").code, 2u);
    auto r = RunNeobox("locksmith " + Quote(MakeTempDir() + "missing.txt"));
    NB_EXPECT_NO_CRASH(r);
    EXPECT_EQ(r.code, 1u) << r.output;
}

// powerdisplay makes gamma ramps and lists the monitors.
TEST(Powerdisplay, RampAndList)
{
    NB_REQUIRE_APPLET("powerdisplay");
    NB_EXPECT_OUTPUT(RunNeobox("powerdisplay ramp 100"), "0 257 32896 65535");
    NB_EXPECT_OUTPUT(RunNeobox("powerdisplay ramp 0"), "0 129 16448 32768");
    auto r = RunNeobox("powerdisplay list");
    NB_EXPECT_NO_CRASH(r);
    EXPECT_NE(r.output.find("Method"), std::string::npos) << r.output;
    EXPECT_EQ(RunNeobox("powerdisplay set 1 volume 50").code, 2u);
    EXPECT_EQ(RunNeobox("powerdisplay ramp 101").code, 2u);
}

// textextract checks its options; the OCR engine is not in Wine.
TEST(Textextract, Usage)
{
    NB_REQUIRE_APPLET("textextract");
    EXPECT_EQ(RunNeobox("textextract -a 1,2,3").code, 2u);
    EXPECT_EQ(RunNeobox("textextract -a 0,0,10,10 -f x.png").code, 2u);
    auto r = RunNeobox("textextract -n -a 0,0,64,32");
    NB_EXPECT_NO_CRASH(r);
}

// zoomit -r records a part of the screen to a GIF and an AVI file.
TEST(Zoomit, Record)
{
    NB_REQUIRE_APPLET("zoomit");
    std::string dir = MakeTempDir();
    auto r = RunNeobox("zoomit -r " + Quote(dir + "a.gif") + " -s 1 -f 5 -a 0,0,64,48");
    NB_EXPECT_OUTPUT(r, "frames");
    EXPECT_EQ(ReadHead(dir + "a.gif", 6), "GIF89a");
    r = RunNeobox("zoomit -r " + Quote(dir + "a.avi") + " -s 1 -f 5 -a 0,0,64,48");
    NB_EXPECT_NO_CRASH(r);
    if (r.code == 0)
        EXPECT_EQ(ReadHead(dir + "a.avi", 4), "RIFF");
    EXPECT_EQ(RunNeobox("zoomit -s 5").code, 2u);
    EXPECT_EQ(RunNeobox("zoomit -r x.gif -a 0,0,10,10 -p").code, 2u);
}

// wincmd ontop checks its arguments.
TEST(Wincmd, OntopUsage)
{
    NB_REQUIRE_APPLET("wincmd");
    auto r = RunNeobox("wincmd ontop \"no window has this title 1234\"");
    NB_EXPECT_NO_CRASH(r);
    EXPECT_NE(r.code, 0u) << r.output;
}
