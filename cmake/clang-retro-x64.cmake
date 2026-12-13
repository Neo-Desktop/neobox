# SPDX-License-Identifier: GPL-3.0-or-later
#
# clang-retro-x64.cmake - Toolchain file for the 64-bit programs.
#
# The programs use msvcrt.dll, which every 64-bit Windows has. They
# operate on Windows Vista to Windows 11.

set(CMAKE_SYSTEM_PROCESSOR AMD64)
set(NEOBOX_RETRO_CFG vista-x64.cfg)
include(${CMAKE_CURRENT_LIST_DIR}/clang-retro.cmake)
