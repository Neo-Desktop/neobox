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
#   NEOBOX_GUI                 ON to build the window mode of the applets
#                              (-gui). It needs clang-retro MFC.
#   NEOBOX_MFC_ROOT            The directory of clang-retro MFC (default:
#                              the NEOBOX_MFC_ROOT environment variable).
#   NEOBOX_BUILD_ID            Text to add to the version, for example a
#                              commit: "2c98c3f" makes 0.3.0+2c98c3f.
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
option(NEOBOX_GUI "Build the window mode of the applets (needs clang-retro MFC)" ON)
set(NEOBOX_MFC_ROOT "$ENV{NEOBOX_MFC_ROOT}" CACHE PATH "Directory of clang-retro MFC")
set(NEOBOX_BUILD_ID "" CACHE STRING "Text to add to the version, for example a commit")

set(NEOBOX_VERSION ${PROJECT_VERSION})
if(NEOBOX_BUILD_ID)
    string(APPEND NEOBOX_VERSION "+${NEOBOX_BUILD_ID}")
endif()

include(cmake/applets.cmake)
include(cmake/drivers.cmake)

# The window mode is on only if MFC is there.
set(NEOBOX_GUI_ENABLED OFF)
if(NEOBOX_GUI)
    include(cmake/mfc.cmake)
    if(NEOBOX_MFC_FOUND)
        set(NEOBOX_GUI_ENABLED ON)
        message(STATUS "neobox window mode: ON (MFC: ${NEOBOX_MFC_LIBRARY})")
    else()
        message(WARNING "neobox window mode: OFF. Set NEOBOX_MFC_ROOT to a clang-retro MFC "
                        "build to turn it on (refer to docs/building.md).")
    endif()
endif()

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
    src/lib/nblnk.cpp
    src/lib/nbwmi.cpp
    src/lib/nbdev.cpp
    src/lib/nbsetup.cpp
    src/lib/nbevt.cpp
    src/lib/nbnet.cpp
    src/lib/nbkdrv.cpp
    src/lib/nbdns.cpp
    src/lib/nbscreen.cpp
    src/lib/nbregex.cpp
    src/lib/nbtext.cpp
    src/lib/nbdl.cpp
    src/lib/nbhotkey.cpp
    src/lib/nbhook.cpp
    src/lib/nbwinpos.cpp
    src/lib/nbmonitor.cpp
    src/lib/nbresident.cpp
    src/lib/nbimage.cpp
    src/lib/nbgif.cpp
    src/lib/nbrecord.cpp)
target_include_directories(neobox_core PUBLIC src)
target_link_libraries(neobox_core PRIVATE neobox_flags)
# nbscreen.cpp uses GDI and the notification area.
target_link_libraries(neobox_core INTERFACE gdi32 shell32)

# The multi-call program.
set(neobox_sources src/neobox.cpp)
set(neobox_libs)
foreach(applet IN LISTS NEOBOX_SELECTED_APPLETS)
    list(APPEND neobox_sources src/applets/${applet}.cpp ${NEOBOX_SOURCES_${applet}})
    list(APPEND neobox_libs ${NEOBOX_LIBS_${applet}})
endforeach()
list(REMOVE_DUPLICATES neobox_libs)
add_executable(neobox ${neobox_sources})
target_compile_definitions(neobox PRIVATE ${NEOBOX_APPLET_DEFINES}
    NEOBOX_VERSION="${NEOBOX_VERSION}")
if(NEOBOX_GUI_ENABLED)
    # The window mode. MFC needs C++ exceptions and RTTI, thus this
    # library does not use neobox_flags.
    add_library(neobox_gui STATIC src/gui/nbgui.cpp)
    target_include_directories(neobox_gui PRIVATE src ${NEOBOX_MFC_INCLUDE_DIR})
    target_compile_definitions(neobox_gui PRIVATE
        _AFX_NOFORCE_LIBS _AFX_NO_DLLMAIN _AFX_MSGMAP_MEMBER_POINTERS
        NEOBOX_VERSION="${NEOBOX_VERSION}")
    target_compile_options(neobox_gui PRIVATE
        -Wall -Wextra -fexceptions -frtti -ffunction-sections -fdata-sections)
    target_link_libraries(neobox_gui PUBLIC neobox_core ${NEOBOX_MFC_LIBRARY}
        ${NEOBOX_MFC_SYSTEM_LIBS})
    # The MFC objects name their libraries in the object files (as
    # "#pragma comment(lib)" does). The linker must find them by name.
    get_filename_component(mfc_lib_dir ${NEOBOX_MFC_LIBRARY} DIRECTORY)
    target_link_directories(neobox_gui PUBLIC ${mfc_lib_dir})
    target_compile_definitions(neobox PRIVATE NB_WITH_GUI)
    target_link_libraries(neobox PRIVATE neobox_gui)
endif()
target_link_libraries(neobox PRIVATE neobox_core neobox_flags ${neobox_libs})

# The springboards: small programs that start neobox.exe with an applet.
if(NEOBOX_SPRINGBOARDS)
    foreach(applet IN LISTS NEOBOX_SELECTED_APPLETS)
        set(sb ${NEOBOX_SPRINGBOARD_PREFIX}${applet})
        add_executable(sb_${applet} src/springboard.cpp)
        set_target_properties(sb_${applet} PROPERTIES OUTPUT_NAME ${sb})
        target_compile_definitions(sb_${applet} PRIVATE NB_APPLET="${applet}")
        target_link_libraries(sb_${applet} PRIVATE neobox_flags)
        if(NEOBOX_GUI_ENABLED)
            # Started from Explorer without arguments, the springboard
            # opens the window mode.
            target_compile_definitions(sb_${applet} PRIVATE NB_HAVE_GUI)
        endif()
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

include(cmake/package.cmake)

if(NEOBOX_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
