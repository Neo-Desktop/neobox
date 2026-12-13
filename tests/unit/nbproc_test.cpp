// SPDX-License-Identifier: GPL-3.0-or-later
//
// nbproc_test.cpp - Unit tests for src/lib/nbproc.cpp.

#include <gtest/gtest.h>

#include <cstring>

#include "lib/nbproc.h"
#include "lib/nbutil.h"

namespace {

/*
 * Returns the entry of the process pid in the snapshot, or nullptr.
 */
const struct nb_proc *FindPid(const struct nb_proclist &pl, DWORD pid)
{
    for (DWORD i = 0; i < pl.count; i++)
        if (pl.procs[i].pid == pid)
            return &pl.procs[i];
    return nullptr;
}

/*
 * Makes a process entry with the given ID and image name.
 */
struct nb_proc MakeProc(DWORD pid, const char *name)
{
    struct nb_proc p;
    std::memset(&p, 0, sizeof p);
    p.pid = pid;
    std::strcpy(p.name, name);
    return p;
}

} // namespace

// The snapshot contains the test process.
TEST(Snapshot, ContainsThisProcess)
{
    struct nb_proclist pl;
    std::memset(&pl, 0, sizeof pl);
    ASSERT_EQ(nb_proc_snapshot(&pl, FALSE), 0u);
    EXPECT_GT(pl.count, 1u);
    const struct nb_proc *self = FindPid(pl, GetCurrentProcessId());
    ASSERT_NE(self, nullptr);
    EXPECT_GE(self->nthreads, 1u);
    nb_proc_free(&pl);
}

// The thread snapshot contains the current thread.
TEST(Snapshot, ThreadsOfThisProcess)
{
    struct nb_proclist pl;
    std::memset(&pl, 0, sizeof pl);
    ASSERT_EQ(nb_proc_snapshot(&pl, TRUE), 0u);
    const struct nb_proc *self = FindPid(pl, GetCurrentProcessId());
    ASSERT_NE(self, nullptr);
    ASSERT_GE(self->thread_count, 1u);
    bool found = false;
    for (DWORD i = 0; i < self->thread_count; i++)
        found = found || self->threads[i].tid == GetCurrentThreadId();
    EXPECT_TRUE(found);
    nb_proc_free(&pl);
}

// A pattern agrees by ID, by name, and by prefix if not exact.
TEST(Match, ByPidAndName)
{
    struct nb_proc p = MakeProc(1234, "Notepad.exe");
    EXPECT_TRUE(nb_proc_match(&p, "1234", TRUE));
    EXPECT_FALSE(nb_proc_match(&p, "123", TRUE));
    EXPECT_TRUE(nb_proc_match(&p, "notepad", TRUE));
    EXPECT_TRUE(nb_proc_match(&p, "NOTEPAD.EXE", TRUE));
    EXPECT_FALSE(nb_proc_match(&p, "note", TRUE));
    EXPECT_TRUE(nb_proc_match(&p, "note", FALSE));
    EXPECT_FALSE(nb_proc_match(&p, "calc", FALSE));
}

// The display name has no ".exe"; process 0 is "Idle".
TEST(DisplayName, StripsExeAndNamesIdle)
{
    char buf[MAX_PATH];
    struct nb_proc p = MakeProc(42, "explorer.exe");
    nb_proc_display_name(&p, buf, sizeof buf);
    EXPECT_STREQ(buf, "explorer");
    struct nb_proc idle = MakeProc(0, "");
    nb_proc_display_name(&idle, buf, sizeof buf);
    EXPECT_STREQ(buf, "Idle");
}
