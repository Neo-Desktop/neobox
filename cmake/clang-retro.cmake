# SPDX-License-Identifier: GPL-3.0-or-later
#
# clang-retro.cmake - Shared part of the clang-retro toolchain files.
# Do not use this file directly. Use clang-retro-x86.cmake or
# clang-retro-x64.cmake.
#
# Input: NEOBOX_RETRO_CFG, the clang-retro config file of the target.
# CLANG_RETRO_ROOT selects the toolchain directory. The default is
# /opt/clang-retro.

set(CMAKE_SYSTEM_NAME Windows)

if(NOT CLANG_RETRO_ROOT)
    if(DEFINED ENV{CLANG_RETRO_ROOT})
        set(CLANG_RETRO_ROOT $ENV{CLANG_RETRO_ROOT})
    else()
        set(CLANG_RETRO_ROOT /opt/clang-retro)
    endif()
endif()

set(CMAKE_C_COMPILER ${CLANG_RETRO_ROOT}/bin/clang)
set(CMAKE_CXX_COMPILER ${CLANG_RETRO_ROOT}/bin/clang++)
foreach(tool ar ranlib)
    if(EXISTS ${CLANG_RETRO_ROOT}/bin/llvm-${tool})
        string(TOUPPER ${tool} TOOL)
        set(CMAKE_${TOOL} ${CLANG_RETRO_ROOT}/bin/llvm-${tool} CACHE FILEPATH "")
    endif()
endforeach()
if(EXISTS ${CLANG_RETRO_ROOT}/bin/llvm-rc)
    set(CMAKE_RC_COMPILER ${CLANG_RETRO_ROOT}/bin/llvm-rc CACHE FILEPATH "")
endif()

# The config file selects the target, the sysroot and the C library.
set(CMAKE_C_FLAGS_INIT "--config=${NEOBOX_RETRO_CFG}")
set(CMAKE_CXX_FLAGS_INIT "--config=${NEOBOX_RETRO_CFG}")
set(CMAKE_EXE_LINKER_FLAGS_INIT "--config=${NEOBOX_RETRO_CFG}")

set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)

# ctest runs the test programs in Wine.
include(${CMAKE_CURRENT_LIST_DIR}/wine.cmake)
