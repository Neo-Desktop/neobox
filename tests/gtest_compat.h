// SPDX-License-Identifier: GPL-3.0-or-later
//
// gtest_compat.h - Makes GoogleTest compile with the picolibc target of
// clang-retro. tests/CMakeLists.txt includes this file in each
// GoogleTest source file when the toolchain needs it.
//
// The target uses the mingw-w64 Windows headers with picolibc in place
// of the mingw-w64 C runtime headers. Thus __MINGW32__ is defined, but
// __MINGW64_VERSION_MAJOR and the Microsoft C runtime function
// _set_error_mode are not.

#ifndef NEOBOX_GTEST_COMPAT_H
#define NEOBOX_GTEST_COMPAT_H

#include <stdlib.h>

// GoogleTest uses this macro to select the mingw-w64 form of
// CRITICAL_SECTION (struct _RTL_CRITICAL_SECTION).
#ifndef __MINGW64_VERSION_MAJOR
#define __MINGW64_VERSION_MAJOR 12
#endif

#ifndef _OUT_TO_STDERR
#define _OUT_TO_STDERR 1

/*
 * Replaces _set_error_mode() of the Microsoft C runtime. picolibc
 * writes abort messages to standard error always, thus the function
 * has nothing to do. Returns 0, the default mode.
 */
static inline int neobox_set_error_mode(int mode)
{
    (void)mode;
    return 0;
}
#define _set_error_mode neobox_set_error_mode
#endif

#endif // NEOBOX_GTEST_COMPAT_H
