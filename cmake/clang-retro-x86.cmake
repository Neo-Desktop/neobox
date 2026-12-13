# SPDX-License-Identifier: GPL-3.0-or-later
#
# clang-retro-x86.cmake - Toolchain file for the 32-bit programs.
#
# The programs use picolibc and libc++ statically. They need no C
# runtime DLL and operate on Windows 95 to Windows 11.

set(CMAKE_SYSTEM_PROCESSOR x86)
set(NEOBOX_RETRO_CFG win32-picolibc.cfg)
include(${CMAKE_CURRENT_LIST_DIR}/clang-retro.cmake)
