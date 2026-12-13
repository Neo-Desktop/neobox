# SPDX-License-Identifier: GPL-3.0-or-later
#
# mingw-w64.cmake - Toolchain file for a quick check build with the
# mingw-w64 GCC of a Linux distribution.
#
# Use it only to check the code. The release programs come from
# clang-retro: a mingw-w64 program imports functions that Windows 9x
# does not have. Select the CPU with -DNEOBOX_MINGW_ARCH=i686 or x86_64
# (the default).

set(CMAKE_SYSTEM_NAME Windows)
if(NOT NEOBOX_MINGW_ARCH)
    set(NEOBOX_MINGW_ARCH x86_64)
endif()
set(CMAKE_SYSTEM_PROCESSOR ${NEOBOX_MINGW_ARCH})
set(CMAKE_C_COMPILER ${NEOBOX_MINGW_ARCH}-w64-mingw32-gcc)
set(CMAKE_CXX_COMPILER ${NEOBOX_MINGW_ARCH}-w64-mingw32-g++)
set(CMAKE_RC_COMPILER ${NEOBOX_MINGW_ARCH}-w64-mingw32-windres)
set(CMAKE_EXE_LINKER_FLAGS_INIT "-static")
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
include(${CMAKE_CURRENT_LIST_DIR}/wine.cmake)
