# SPDX-License-Identifier: GPL-3.0-or-later
#
# drivers.cmake - Builds the neobox kernel driver for x86 (nbkrnl.sys,
# Windows 2000 and later) and x64 (nbkrnl64.sys, Vista and later) with
# the DDK configs of clang-retro, and signs them.
#
# Options:
#   NEOBOX_DRIVERS     Build the drivers (default ON). The build needs
#                      the clang-retro toolchain; other toolchains skip
#                      the drivers.
#   NEOBOX_SIGN_PFX    A PKCS #12 file (.pfx) with a code signing
#                      certificate and its key. If set, osslsigncode
#                      signs the drivers (SHA-256).
#   NEOBOX_SIGN_PASS   The password of the .pfx file (can be empty).
#
# Both builds (x86 and x64) make both drivers, because a 32-bit
# neobox.exe on 64-bit Windows loads nbkrnl64.sys.

option(NEOBOX_DRIVERS "Build the neobox kernel driver (clang-retro only)" ON)
set(NEOBOX_SIGN_PFX "" CACHE FILEPATH "PKCS #12 file to sign the drivers with")
set(NEOBOX_SIGN_PASS "" CACHE STRING "Password of NEOBOX_SIGN_PFX")

set(NEOBOX_DRIVERS_BUILT OFF)
if(NEOBOX_DRIVERS AND CLANG_RETRO_ROOT AND EXISTS ${CLANG_RETRO_ROOT}/bin/clang)
    set(nbk_src ${CMAKE_SOURCE_DIR}/drivers/nbkrnl.c)
    set(nbk_deps ${nbk_src} ${CMAKE_SOURCE_DIR}/drivers/nbkioctl.h)
    set(nbk_outputs)
    set(nbk_pass)
    if(NEOBOX_SIGN_PFX)
        find_program(OSSLSIGNCODE osslsigncode REQUIRED)
        # The password goes in a file, so that it is not in the build log.
        if(NOT NEOBOX_SIGN_PASS STREQUAL "")
            file(WRITE ${CMAKE_BINARY_DIR}/sign.pass "${NEOBOX_SIGN_PASS}")
            set(nbk_pass -readpass ${CMAKE_BINARY_DIR}/sign.pass)
        endif()
    endif()
    foreach(arch x86 x64)
        if(arch STREQUAL "x86")
            set(cfg win2000-ddk.cfg)
            set(out ${CMAKE_BINARY_DIR}/nbkrnl.sys)
        else()
            set(cfg vista-x64-ddk.cfg)
            set(out ${CMAKE_BINARY_DIR}/nbkrnl64.sys)
        endif()
        set(cmds COMMAND ${CLANG_RETRO_ROOT}/bin/clang --config=${cfg} -O2 -Wall -Wextra
            -I${CMAKE_SOURCE_DIR}/drivers ${nbk_src} -o ${out})
        if(NEOBOX_SIGN_PFX)
            list(APPEND cmds
                COMMAND ${OSSLSIGNCODE} sign -pkcs12 ${NEOBOX_SIGN_PFX} ${nbk_pass}
                    -h sha256 -n "neobox kernel driver" -in ${out} -out ${out}.signed
                COMMAND ${CMAKE_COMMAND} -E rename ${out}.signed ${out})
        endif()
        add_custom_command(OUTPUT ${out} ${cmds} DEPENDS ${nbk_deps}
            COMMENT "Building the ${arch} neobox driver" VERBATIM)
        list(APPEND nbk_outputs ${out})
    endforeach()
    add_custom_target(nbkrnl ALL DEPENDS ${nbk_outputs})
    set(NEOBOX_DRIVERS_BUILT ON)
endif()
message(STATUS "neobox kernel driver: ${NEOBOX_DRIVERS_BUILT}")
