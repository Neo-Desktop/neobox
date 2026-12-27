# SPDX-License-Identifier: GPL-3.0-or-later
#
# tests/CMakeLists.txt - The GoogleTest programs.
#
#   neobox_unit_tests    Tests the shared functions in src/lib/.
#   neobox_applet_tests  Starts neobox.exe and the springboards and
#                        examines their output.
#
# GoogleTest comes from its release archive. To build without network
# access, set NEOBOX_GTEST_SOURCE_DIR to a GoogleTest source directory.

set(NEOBOX_GTEST_SOURCE_DIR "" CACHE PATH "GoogleTest source directory (empty: download)")
set(NEOBOX_GTEST_URL
    "https://github.com/google/googletest/archive/refs/tags/v1.17.0.tar.gz"
    CACHE STRING "GoogleTest release archive")

set(gtest_disable_pthreads ON CACHE BOOL "" FORCE)
set(BUILD_GMOCK OFF CACHE BOOL "" FORCE)
set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)

if(NEOBOX_GTEST_SOURCE_DIR)
    add_subdirectory(${NEOBOX_GTEST_SOURCE_DIR} ${CMAKE_BINARY_DIR}/googletest EXCLUDE_FROM_ALL)
else()
    include(FetchContent)
    FetchContent_Declare(googletest URL ${NEOBOX_GTEST_URL})
    FetchContent_MakeAvailable(googletest)
endif()

# clang-retro's picolibc target uses the mingw-w64 Windows headers with
# picolibc in place of the mingw-w64 C runtime headers. GoogleTest
# expects macros and functions of that C runtime. gtest_compat.h gives
# them. Refer to that file.
include(CheckCXXSourceCompiles)
check_cxx_source_compiles("
#include <windows.h>
#include <stdlib.h>
#if defined(__MINGW32__) && (!defined(__MINGW64_VERSION_MAJOR) || !defined(_OUT_TO_STDERR))
#error needs gtest_compat.h
#endif
int main() { return 0; }" NEOBOX_GTEST_NATIVE)
if(NOT NEOBOX_GTEST_NATIVE)
    foreach(t gtest gtest_main)
        target_compile_options(${t} PUBLIC
            -include ${CMAKE_CURRENT_SOURCE_DIR}/gtest_compat.h)
    endforeach()
endif()

add_executable(neobox_unit_tests
    unit/nbutil_test.cpp
    unit/nbproc_test.cpp
    unit/nbsec_test.cpp
    unit/nbhash_test.cpp
    unit/nbdns_test.cpp
    unit/nbregex_test.cpp
    unit/nbinput_test.cpp
    unit/nbgif_test.cpp)
target_link_libraries(neobox_unit_tests PRIVATE neobox_core gtest gtest_main wsock32)
add_test(NAME unit COMMAND neobox_unit_tests)

add_executable(neobox_applet_tests
    applets/runner.cpp
    applets/core_test.cpp
    applets/pstools_test.cpp
    applets/files_test.cpp
    applets/network_test.cpp
    applets/taskmgr_test.cpp
    applets/tools_test.cpp
    applets/phase4_test.cpp
    applets/phase5_test.cpp
    applets/phase6_test.cpp
    applets/phase7_test.cpp
    applets/phase8_test.cpp
    applets/phase9_test.cpp
    applets/phase10_test.cpp
    applets/phase11_test.cpp
    applets/phase12_test.cpp
    applets/phase13_test.cpp
    applets/phase14_test.cpp
    applets/phase15_test.cpp
    applets/phase16_test.cpp
    applets/phase17_test.cpp
    applets/phase18_test.cpp)
target_include_directories(neobox_applet_tests PRIVATE applets)
target_link_libraries(neobox_applet_tests PRIVATE neobox_core gtest gtest_main ws2_32)
add_dependencies(neobox_applet_tests neobox)
target_compile_definitions(neobox_applet_tests PRIVATE
    NB_TEST_VERSION="${NEOBOX_VERSION}"
    NB_TEST_SPRINGBOARD_PREFIX="${NEOBOX_SPRINGBOARD_PREFIX}"
    NB_TEST_SPRINGBOARDS=$<BOOL:${NEOBOX_SPRINGBOARDS}>
    NB_TEST_GUI_BUILT=$<BOOL:${NEOBOX_GUI_ENABLED}>)
if(NEOBOX_SPRINGBOARDS)
    foreach(applet IN LISTS NEOBOX_SELECTED_APPLETS)
        add_dependencies(neobox_applet_tests sb_${applet})
    endforeach()
endif()
add_test(NAME applets COMMAND neobox_applet_tests)

# Each function must have a documentation comment.
find_package(Python3 COMPONENTS Interpreter QUIET)
if(Python3_Interpreter_FOUND)
    add_test(NAME docs COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tools/check-docs.py)
endif()
