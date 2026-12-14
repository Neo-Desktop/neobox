# SPDX-License-Identifier: GPL-3.0-or-later
#
# mfc.cmake - Finds clang-retro MFC for the window mode (NEOBOX_GUI).
#
# NEOBOX_MFC_ROOT is the source tree of clang-retro/mfc after "make
# static", or the prefix of "make install". This file looks for:
#
#   include/afxwin.h or include/mfc/afxwin.h
#   build/<config>/libmfc.a   (for example build/win32-picolibc)
#   build/<triple>/libmfc.a   (for example build/x86_64-w64-mingw32)
#   lib/libmfc.a
#
# Sets these variables:
#   NEOBOX_MFC_FOUND        TRUE if the headers and the library are there.
#   NEOBOX_MFC_INCLUDE_DIR  The directory of afxwin.h.
#   NEOBOX_MFC_LIBRARY      The path of libmfc.a (the ANSI library).
#   NEOBOX_MFC_SYSTEM_LIBS  The Windows libraries that MFC needs.

set(NEOBOX_MFC_FOUND FALSE)
set(NEOBOX_MFC_INCLUDE_DIR "")
set(NEOBOX_MFC_LIBRARY "")
set(NEOBOX_MFC_SYSTEM_LIBS
    user32 gdi32 comdlg32 comctl32 shell32 advapi32 winspool ole32 oleaut32 uuid
    oledlg urlmon wininet ws2_32 odbc32)

if(NEOBOX_MFC_ROOT)
    foreach(dir ${NEOBOX_MFC_ROOT}/include ${NEOBOX_MFC_ROOT}/include/mfc)
        if(EXISTS ${dir}/afxwin.h)
            set(NEOBOX_MFC_INCLUDE_DIR ${dir})
            break()
        endif()
    endforeach()

    set(candidates)
    if(NEOBOX_RETRO_CFG)
        get_filename_component(cfg_name ${NEOBOX_RETRO_CFG} NAME_WE)
        list(APPEND candidates ${NEOBOX_MFC_ROOT}/build/${cfg_name})
    endif()
    if(NEOBOX_MINGW_ARCH)
        list(APPEND candidates ${NEOBOX_MFC_ROOT}/build/${NEOBOX_MINGW_ARCH}-w64-mingw32)
    endif()
    list(APPEND candidates ${NEOBOX_MFC_ROOT}/lib)
    foreach(dir IN LISTS candidates)
        if(EXISTS ${dir}/libmfc.a)
            set(NEOBOX_MFC_LIBRARY ${dir}/libmfc.a)
            break()
        endif()
    endforeach()

    if(NEOBOX_MFC_INCLUDE_DIR AND NEOBOX_MFC_LIBRARY)
        set(NEOBOX_MFC_FOUND TRUE)
    endif()
endif()
