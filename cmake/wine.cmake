# SPDX-License-Identifier: GPL-3.0-or-later
#
# wine.cmake - Lets ctest run the Windows test programs in Wine when
# the build computer is not Windows. Set NEOBOX_WINE to the Wine
# command, or leave it empty to find "wine" on PATH.

if(NOT CMAKE_HOST_WIN32)
    if(NOT NEOBOX_WINE)
        find_program(NEOBOX_WINE wine)
    endif()
    if(NEOBOX_WINE)
        set(CMAKE_CROSSCOMPILING_EMULATOR ${NEOBOX_WINE})
    endif()
endif()
