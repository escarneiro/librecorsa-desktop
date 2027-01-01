# packaging: what a Linux desktop needs to list and start the program, and the licences that go with it.
# Installed by `cmake --install`; the Flatpak (flatpak/) is built on it.
include(GNUInstallDirs)

set(LCD_REPOSITORY ${PROJECT_SOURCE_DIR}/..)

if(NOT WIN32)
    configure_file(librecorsa-desktop.desktop.in ${LCD_APP_ID}.desktop @ONLY)
    configure_file(librecorsa-desktop.metainfo.xml.in ${LCD_APP_ID}.metainfo.xml @ONLY)
    install(FILES ${CMAKE_CURRENT_BINARY_DIR}/${LCD_APP_ID}.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
    install(FILES ${CMAKE_CURRENT_BINARY_DIR}/${LCD_APP_ID}.metainfo.xml DESTINATION ${CMAKE_INSTALL_DATADIR}/metainfo)
    # LibreCorsa's own icon, used with its author's permission (see README.md)
    install(FILES ${LCD_REPOSITORY}/public/branding/icon-512.png
        DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/512x512/apps RENAME ${LCD_APP_ID}.png)
endif()

# The program's licence, its credits, and the licences of the code and fonts built into it
set(LCD_LICENCE_DIR ${CMAKE_INSTALL_DATADIR}/licenses/librecorsa-desktop CACHE STRING "Where the licences go")
set(LCD_LICENCES ${LCD_LICENCE_DIR})
install(FILES ${LCD_REPOSITORY}/LICENSE ${LCD_REPOSITORY}/CREDITS.md ${LCD_REPOSITORY}/THIRD_PARTY_NOTICES.md
    ${LCD_REPOSITORY}/TRADEMARK.md DESTINATION ${LCD_LICENCES})
# The spotter's voices
install(FILES ${LCD_REPOSITORY}/public/audio/spotter/LICENSE.txt DESTINATION ${LCD_LICENCES} RENAME LICENSE.spotter)
install(FILES ${PROJECT_SOURCE_DIR}/third_party/v8-math/LICENSE DESTINATION ${LCD_LICENCES} RENAME LICENSE.v8)
install(FILES ${PROJECT_SOURCE_DIR}/third_party/lucide/LICENSE DESTINATION ${LCD_LICENCES} RENAME LICENSE.lucide)
install(FILES ${PROJECT_SOURCE_DIR}/third_party/basisu/LICENSE DESTINATION ${LCD_LICENCES} RENAME LICENSE.basisu)
install(FILES ${PROJECT_SOURCE_DIR}/third_party/core-math/LICENSE DESTINATION ${LCD_LICENCES} RENAME LICENSE.core-math)
install(FILES ${PROJECT_SOURCE_DIR}/third_party/v8-math/LICENSE.fdlibm ${PROJECT_SOURCE_DIR}/audio/LICENSE.chromium
    ${PROJECT_SOURCE_DIR}/render/LICENSE.atmosphere ${PROJECT_SOURCE_DIR}/render/LICENSE.clouds
    ${LCD_REPOSITORY}/src/app/fonts/OFL-Geist.txt ${LCD_REPOSITORY}/src/app/fonts/OFL-ChakraPetch.txt
    DESTINATION ${LCD_LICENCES})
if(LCD_ONLINE_LICENCES)
    install(FILES ${LCD_ONLINE_LICENCES}/LICENSE DESTINATION ${LCD_LICENCES} RENAME LICENSE.libdatachannel)
    install(FILES ${LCD_ONLINE_LICENCES}/deps/libjuice/LICENSE DESTINATION ${LCD_LICENCES} RENAME LICENSE.libjuice)
    install(FILES ${LCD_ONLINE_LICENCES}/deps/usrsctp/LICENSE.md DESTINATION ${LCD_LICENCES} RENAME LICENSE.usrsctp)
    install(FILES ${LCD_ONLINE_LICENCES}/deps/plog/LICENSE DESTINATION ${LCD_LICENCES} RENAME LICENSE.plog)
endif()
