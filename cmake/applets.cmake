# SPDX-License-Identifier: GPL-3.0-or-later
#
# applets.cmake - Finds the applets and reads the NEOBOX_APPLETS option.
#
# Sets these variables:
#   NEOBOX_ALL_APPLETS       All applets in src/applets/.
#   NEOBOX_SELECTED_APPLETS  The applets of this build.
#   NEOBOX_APPLET_DEFINES    NB_WITH_name for each selected applet.
#   NEOBOX_GUI_APPLETS       Applets that open a window.
#   NEOBOX_LIBS_name         Libraries that the applet "name" needs.
#   NEOBOX_SOURCES_name      More source files of the applet "name".

file(GLOB applet_files RELATIVE ${CMAKE_CURRENT_SOURCE_DIR}/src/applets
     ${CMAKE_CURRENT_SOURCE_DIR}/src/applets/*.cpp)
set(NEOBOX_ALL_APPLETS)
foreach(f IN LISTS applet_files)
    get_filename_component(name ${f} NAME_WE)
    list(APPEND NEOBOX_ALL_APPLETS ${name})
endforeach()
list(SORT NEOBOX_ALL_APPLETS)

# Libraries that an applet needs, in addition to kernel32, user32 and
# advapi32. Other DLLs are loaded at run time.
set(NEOBOX_LIBS_ping wsock32)
set(NEOBOX_LIBS_whois wsock32)
set(NEOBOX_LIBS_dig wsock32)
set(NEOBOX_LIBS_dnsquery wsock32)
set(NEOBOX_LIBS_wakeonlan wsock32)
set(NEOBOX_LIBS_arp wsock32)
set(NEOBOX_LIBS_pinginfo wsock32)
set(NEOBOX_LIBS_nc wsock32)
set(NEOBOX_LIBS_bwtest wsock32)
set(NEOBOX_LIBS_testlimit gdi32)
set(NEOBOX_LIBS_bginfo wsock32 gdi32)
set(NEOBOX_LIBS_zoomit gdi32 shell32)
set(NEOBOX_LIBS_fetch gdi32)
set(NEOBOX_LIBS_sound winmm)
set(NEOBOX_LIBS_fonts gdi32)
set(NEOBOX_LIBS_cmdpal ole32 shell32)
set(NEOBOX_LIBS_taskmgr gdi32 comctl32 shell32)

# More source files of an applet, in a subdirectory with the applet name.
set(NEOBOX_SOURCES_taskmgr
    src/applets/taskmgr/apphist.cpp
    src/applets/taskmgr/efficiency.cpp
    src/applets/taskmgr/perfdata.cpp
    src/applets/taskmgr/procicon.cpp)

# Applets that open a window. Their springboards have no console.
set(NEOBOX_GUI_APPLETS taskmgr zoomit ruler croplock grabmove shortcuts mousejump peek textextract)

# Accept "ps kill" and "ps,kill" as well as the CMake list "ps;kill".
string(REPLACE "," ";" sel "${NEOBOX_APPLETS}")
string(REPLACE " " ";" sel "${sel}")
list(REMOVE_ITEM sel "")
if(sel STREQUAL "all" OR sel STREQUAL "")
    set(NEOBOX_SELECTED_APPLETS ${NEOBOX_ALL_APPLETS})
else()
    set(NEOBOX_SELECTED_APPLETS)
    foreach(a IN LISTS sel)
        if(NOT a IN_LIST NEOBOX_ALL_APPLETS)
            message(FATAL_ERROR "Unknown applet: ${a}. The applets are: ${NEOBOX_ALL_APPLETS}")
        endif()
        list(APPEND NEOBOX_SELECTED_APPLETS ${a})
    endforeach()
    list(REMOVE_DUPLICATES NEOBOX_SELECTED_APPLETS)
endif()

set(NEOBOX_APPLET_DEFINES)
foreach(a IN LISTS NEOBOX_SELECTED_APPLETS)
    list(APPEND NEOBOX_APPLET_DEFINES NB_WITH_${a})
endforeach()
message(STATUS "neobox applets: ${NEOBOX_SELECTED_APPLETS}")
