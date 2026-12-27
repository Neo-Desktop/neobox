# SPDX-License-Identifier: GPL-3.0-or-later
#
# package.cmake - Selects the files that users get, and makes the ZIP
# packages with CPack. Include it after the program targets exist.
#
# Example:
#
#   cmake --build --preset x86
#   cpack --config build/x86/CPackConfig.cmake -B packages
#
# This makes packages/neobox-x86.zip. The package does not contain the
# test programs.

set(nb_programs neobox)
if(NEOBOX_SPRINGBOARDS)
    foreach(applet IN LISTS NEOBOX_SELECTED_APPLETS)
        list(APPEND nb_programs sb_${applet})
    endforeach()
endif()
install(TARGETS ${nb_programs} RUNTIME DESTINATION .)

if(NEOBOX_DRIVERS_BUILT)
    install(FILES ${nbk_outputs} DESTINATION .)
    # CI puts the test certificate here if it signs the drivers.
    install(FILES ${CMAKE_BINARY_DIR}/nbkrnl-test.cer DESTINATION . OPTIONAL)
endif()

# The licence texts of neobox and of the code that it contains.
install(FILES LICENSE DESTINATION . RENAME LICENSE.txt)
install(FILES third_party/fluentui-system-icons/LICENSE
        DESTINATION licenses RENAME fluentui-system-icons.txt)
if(NEOBOX_GUI_ENABLED)
    file(GLOB mfc_license ${NEOBOX_MFC_ROOT}/LICENSE*)
    if(mfc_license)
        list(GET mfc_license 0 mfc_license)
        install(FILES ${mfc_license} DESTINATION licenses RENAME mfc.txt)
    else()
        message(WARNING "No LICENSE file in ${NEOBOX_MFC_ROOT}. Do not release this package.")
    endif()
endif()

# The licence texts of the static C and C++ libraries (clang-retro only).
# The place of an import library shows the sysroot of the config file.
if(NEOBOX_RETRO_CFG)
    execute_process(
        COMMAND ${CMAKE_CXX_COMPILER} --config=${NEOBOX_RETRO_CFG} -print-file-name=libkernel32.a
        OUTPUT_VARIABLE kernel32_lib OUTPUT_STRIP_TRAILING_WHITESPACE)
    get_filename_component(kernel32_lib "${kernel32_lib}" REALPATH)
    string(REGEX REPLACE "(/sysroots/[^/]+)/.*" "\\1/share/licenses" toolchain_licenses
           "${kernel32_lib}")
    if(IS_DIRECTORY "${toolchain_licenses}")
        install(DIRECTORY ${toolchain_licenses}/ DESTINATION licenses/toolchain)
    else()
        message(WARNING "Cannot find the licence texts of the toolchain (${kernel32_lib}). "
                        "Do not release this package.")
    endif()
endif()

# The toolchain does not include the licence text of picolibc.
if(NEOBOX_RETRO_CFG MATCHES "picolibc")
    install(FILES third_party/picolibc/COPYING.picolibc
            DESTINATION licenses RENAME picolibc.txt)
endif()

install(FILES README.md DESTINATION .)
install(DIRECTORY docs DESTINATION .)

set(CPACK_GENERATOR ZIP)
set(CPACK_PACKAGE_VERSION ${NEOBOX_VERSION})
# The packages have the names of the presets: neobox-x86, neobox-x64.
if(CMAKE_SYSTEM_PROCESSOR STREQUAL "AMD64")
    set(CPACK_PACKAGE_FILE_NAME neobox-x64)
else()
    set(CPACK_PACKAGE_FILE_NAME neobox-${CMAKE_SYSTEM_PROCESSOR})
endif()
include(CPack)
