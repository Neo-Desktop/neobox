# SPDX-License-Identifier: GPL-3.0-or-later
#
# CMakeLists.txt - The build of neobox.
#
# Use a toolchain file from cmake/ to select the target. Examples:
#
#   cmake -S . -B build/x86 -G Ninja -DCMAKE_TOOLCHAIN_FILE=cmake/clang-retro-x86.cmake
#   cmake --build build/x86
#   ctest --test-dir build/x86
#
# Options (set them with -D on the cmake command line):
#
#   NEOBOX_APPLETS             "all", or a list of applets: "ps;kill".
#   NEOBOX_SPRINGBOARDS        ON to build one springboard per applet.
#   NEOBOX_SPRINGBOARD_PREFIX  A prefix for the springboard file names
#                              (default "nb": nbping.exe).
#   NEOBOX_BUILD_TESTS         ON to build the GoogleTest programs.
#
# Refer to docs/building.md.

cmake_minimum_required(VERSION 3.16)
project(neobox VERSION 0.3.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE MinSizeRel CACHE STRING "Build type" FORCE)
endif()

# All programs go into one directory, so that the springboards and the
# test programs find neobox.exe next to them.
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR})

set(NEOBOX_APPLETS "all" CACHE STRING "Applets to build: all, or a list such as ps;kill")
option(NEOBOX_SPRINGBOARDS "Build one springboard program for each applet" ON)
set(NEOBOX_SPRINGBOARD_PREFIX "nb" CACHE STRING "Prefix for the springboard file names")
option(NEOBOX_BUILD_TESTS "Build the GoogleTest programs" ON)

include(cmake/applets.cmake)

# Flags of the neobox programs. The programs do not use C++ exceptions
# or RTTI: this keeps them small and needs no unwind tables.
add_library(neobox_flags INTERFACE)
target_compile_options(neobox_flags INTERFACE
    -Wall -Wextra -fno-exceptions -fno-rtti -ffunction-sections -fdata-sections)
target_link_options(neobox_flags INTERFACE -Wl,--gc-sections)

# The shared functions of the applets.
add_library(neobox_core STATIC
    src/lib/nbutil.cpp
    src/lib/nbproc.cpp
    src/lib/nbsec.cpp
    src/lib/nbhash.cpp
    src/lib/nblnk.cpp)
target_include_directories(neobox_core PUBLIC src)
target_link_libraries(neobox_core PRIVATE neobox_flags)

# The multi-call program.
set(neobox_sources src/neobox.cpp)
set(neobox_libs)
foreach(applet IN LISTS NEOBOX_SELECTED_APPLETS)
    list(APPEND neobox_sources src/applets/${applet}.cpp ${NEOBOX_SOURCES_${applet}})
    list(APPEND neobox_libs ${NEOBOX_LIBS_${applet}})
endforeach()
list(REMOVE_DUPLICATES neobox_libs)
add_executable(neobox ${neobox_sources})
target_compile_definitions(neobox PRIVATE ${NEOBOX_APPLET_DEFINES})
target_link_libraries(neobox PRIVATE neobox_core neobox_flags ${neobox_libs})

# The springboards: small programs that start neobox.exe with an applet.
if(NEOBOX_SPRINGBOARDS)
    foreach(applet IN LISTS NEOBOX_SELECTED_APPLETS)
        set(sb ${NEOBOX_SPRINGBOARD_PREFIX}${applet})
        add_executable(sb_${applet} src/springboard.cpp)
        set_target_properties(sb_${applet} PROPERTIES OUTPUT_NAME ${sb})
        target_compile_definitions(sb_${applet} PRIVATE NB_APPLET="${applet}")
        target_link_libraries(sb_${applet} PRIVATE neobox_flags)
        if(applet IN_LIST NEOBOX_GUI_APPLETS)
            # A window applet: a Windows program without a console.
            set_target_properties(sb_${applet} PROPERTIES WIN32_EXECUTABLE ON)
            target_compile_definitions(sb_${applet} PRIVATE NB_GUI)
        endif()
        add_dependencies(sb_${applet} neobox)
    endforeach()
endif()

add_custom_target(applets
    COMMAND ${CMAKE_COMMAND} -E echo "Applets: ${NEOBOX_ALL_APPLETS}"
    COMMAND ${CMAKE_COMMAND} -E echo "Selected: ${NEOBOX_SELECTED_APPLETS}"
    VERBATIM)

if(NEOBOX_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
