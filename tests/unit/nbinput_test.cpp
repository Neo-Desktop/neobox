// SPDX-License-Identifier: GPL-3.0-or-later
//
// nbinput_test.cpp - Unit tests for the input libraries: the hot key
// texts of src/lib/nbhotkey.cpp, the listener list and ring buffer of
// src/lib/nbhook.cpp with a benchmark, and the monitor list of
// src/lib/nbmonitor.cpp.

#include <windows.h>

#include <gtest/gtest.h>

#include <string>

#include "lib/nbhook.h"
#include "lib/nbhotkey.h"
#include "lib/nbmonitor.h"

namespace {

/*
 * Reads a hot key text and writes it again. Returns "<bad>" if the
 * text is not a hot key.
 */
std::string RoundTrip(const char *text)
{
    UINT mods, vk;
    if (!nb_hotkey_parse(text, &mods, &vk))
        return "<bad>";
    char buf[64];
    nb_hotkey_format(mods, vk, buf, sizeof buf);
    return buf;
}

/* A listener that counts events and removes one key. */
class CountListener : public nb_input_listener {
public:
    /*
     * Makes a listener for mask that removes the key eat_vk.
     */
    CountListener(DWORD mask, DWORD eat_vk) : nb_input_listener(mask), eat(eat_vk) {}

    /*
     * Counts the event. Returns TRUE for the key eat.
     */
    BOOL on_input(const nb_input_event &e) override
    {
        seen++;
        return e.kind == NB_HOOK_KEYBOARD && e.vk == eat;
    }

    /*
     * Counts the deferred event.
     */
    void on_deferred(const nb_input_event &e) override
    {
        (void)e;
        deferred++;
    }

    DWORD eat;        // The key to remove.
    int seen = 0;     // Events in on_input.
    int deferred = 0; // Events in on_deferred.
};

/*
 * Makes a keyboard event for the key vk.
 */
nb_input_event Key(DWORD vk)
{
    nb_input_event e = {};
    e.kind = NB_HOOK_KEYBOARD;
    e.msg = WM_KEYDOWN;
    e.vk = vk;
    return e;
}

} // namespace

// Hot key texts: modifiers in any order and case, named keys, errors.
TEST(NbHotkey, Parse)
{
    EXPECT_EQ(RoundTrip("Win+Ctrl+T"), "Win+Ctrl+T");
    EXPECT_EQ(RoundTrip("ctrl-win-t"), "Win+Ctrl+T");
    EXPECT_EQ(RoundTrip("Alt+F4"), "Alt+F4");
    EXPECT_EQ(RoundTrip("Shift+Alt+Space"), "Alt+Shift+Space");
    EXPECT_EQ(RoundTrip("Ctrl+PageUp"), "Ctrl+PageUp");
    EXPECT_EQ(RoundTrip("Ctrl++"), "Ctrl+Plus");
    EXPECT_EQ(RoundTrip("Ctrl+-"), "Ctrl+Minus");
    EXPECT_EQ(RoundTrip("F24"), "F24");
    EXPECT_EQ(RoundTrip("Ctrl+0x41"), "Ctrl+A");
    EXPECT_EQ(RoundTrip("Ctrl"), "<bad>");
    EXPECT_EQ(RoundTrip("Ctrl+A+B"), "<bad>");
    EXPECT_EQ(RoundTrip("Ctrl+Nothing"), "<bad>");
    EXPECT_EQ(RoundTrip(""), "<bad>");
    EXPECT_EQ(nb_key_from_name("F25"), 0u);
    EXPECT_EQ(nb_key_from_name("esc"), static_cast<UINT>(VK_ESCAPE));
}

// The first listener that removes an event stops the others; deferred
// events reach on_deferred through the ring.
TEST(NbHook, Dispatch)
{
    CountListener a(NB_HOOK_KEYBOARD | NB_HOOK_DEFER, 'A');
    CountListener b(NB_HOOK_KEYBOARD | NB_HOOK_MOUSE, 0);
    nb_hook_add(&a);
    nb_hook_add(&b);
    nb_input_event ka = Key('A'), kb = Key('B'), m = {};
    m.kind = NB_HOOK_MOUSE;
    m.msg = WM_MOUSEMOVE;
    EXPECT_TRUE(nb_hook_dispatch(&ka));
    EXPECT_FALSE(nb_hook_dispatch(&kb));
    EXPECT_FALSE(nb_hook_dispatch(&m));
    EXPECT_EQ(a.seen, 2);
    EXPECT_EQ(b.seen, 2);
    EXPECT_EQ(a.deferred, 0);
    nb_hook_pump();
    EXPECT_EQ(a.deferred, 2);
    EXPECT_EQ(b.deferred, 0);
    nb_hook_remove(&a);
    nb_hook_remove(&b);
}

// A full ring counts the lost events and does not grow.
TEST(NbHook, RingFull)
{
    CountListener a(NB_HOOK_KEYBOARD | NB_HOOK_DEFER, 0);
    nb_hook_add(&a);
    DWORD lost = nb_hook_lost();
    nb_input_event k = Key('C');
    for (int i = 0; i < 300; i++)
        nb_hook_dispatch(&k);
    EXPECT_EQ(nb_hook_lost() - lost, 300u - 256u);
    nb_hook_pump();
    EXPECT_EQ(a.deferred, 256);
    nb_hook_remove(&a);
}

// Benchmark: the hook path with three listeners must stay far below
// the time that Windows allows a low-level hook (LowLevelHooksTimeout).
TEST(NbHook, DispatchSpeed)
{
    CountListener a(NB_HOOK_KEYBOARD, 'Z'), b(NB_HOOK_KEYBOARD, 'Y'),
        c(NB_HOOK_KEYBOARD | NB_HOOK_DEFER, 'X');
    nb_hook_add(&a);
    nb_hook_add(&b);
    nb_hook_add(&c);
    nb_input_event k = Key('Q');
    const int n = 200000;
    LARGE_INTEGER f, t0, t1;
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&t0);
    for (int i = 0; i < n; i++) {
        nb_hook_dispatch(&k);
        if ((i & 127) == 127)
            nb_hook_pump();
    }
    QueryPerformanceCounter(&t1);
    nb_hook_pump();
    double us = (double)(t1.QuadPart - t0.QuadPart) * 1e6 / (double)f.QuadPart / n;
    printf("nb_hook_dispatch: %.3f us for each event\n", us);
    EXPECT_LT(us, 5.0);
    nb_hook_remove(&a);
    nb_hook_remove(&b);
    nb_hook_remove(&c);
}

// The monitor list always has a primary monitor first, and the point
// search finds the nearest monitor.
TEST(NbMonitor, List)
{
    nb_monitor m[NB_MAX_MONITORS];
    int n = nb_monitors(m, NB_MAX_MONITORS);
    ASSERT_GE(n, 1);
    EXPECT_TRUE(m[0].primary);
    EXPECT_GT(m[0].area.right, m[0].area.left);
    nb_monitor two[2] = {};
    SetRect(&two[0].area, 0, 0, 100, 100);
    SetRect(&two[1].area, 100, 0, 200, 100);
    POINT in = {150, 50}, out = {500, 50};
    EXPECT_EQ(nb_monitor_at(two, 2, in), 1);
    EXPECT_EQ(nb_monitor_at(two, 2, out), 1);
    RECT r = {80, 10, 130, 20};
    EXPECT_EQ(nb_monitor_of_rect(two, 2, &r), 1);
}
