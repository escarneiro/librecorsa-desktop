# app: the Qt program
find_package(Qt6 6.5 REQUIRED COMPONENTS Gui Quick QuickControls2)

add_executable(librecorsa-desktop
    force_test.cpp
    force_test.hpp
    frame_limiter.hpp
    hud_model.cpp
    hud_model.hpp
    frame_timings.hpp
    input_status.cpp
    input_status.hpp
    main.cpp
    qml_overlay.cpp
    qml_overlay.hpp
    render_window.cpp
    render_window.hpp
    scene_controls.cpp
    scene_controls.hpp
    self_test.cpp
    self_test.hpp
    sound_test.cpp
    sound_test.hpp
    track_painter.cpp
    track_painter.hpp)
set_target_properties(librecorsa-desktop PROPERTIES AUTOMOC ON)
target_link_libraries(librecorsa-desktop PRIVATE lcd_audio lcd_core lcd_hud lcd_input lcd_render Qt6::Gui Qt6::Quick Qt6::QuickControls2)
target_compile_definitions(librecorsa-desktop PRIVATE LCD_VERSION="${PROJECT_VERSION}" QT_NO_CAST_TO_ASCII
    # Where the repository is on this computer: for development only, until the program has its own content folder
    LCD_DEFAULT_CAR="${PROJECT_SOURCE_DIR}/../test-content/cars/pontiac-bonneville-1958/cars/bonneville-58/bonneville-58.glb"
    LCD_DEFAULT_TRACK="${PROJECT_SOURCE_DIR}/../test-content/tracks/test_pad/track_data.json"
    LCD_DEFAULT_RECORDING="${PROJECT_SOURCE_DIR}/traces/test-pad-lap.lctrace")
qt_add_resources(librecorsa-desktop qml PREFIX / FILES qml/Main.qml qml/Hud.qml qml/PauseMenu.qml)
# The HUD's faces, the web version's own (SIL OFL 1.1, licences beside them): Geist Mono, Chakra Petch
set(LCD_FONTS ${PROJECT_SOURCE_DIR}/../src/app/fonts)
set_source_files_properties(${LCD_FONTS}/geist-mono-variable.woff2 PROPERTIES QT_RESOURCE_ALIAS geist-mono.woff2)
set_source_files_properties(${LCD_FONTS}/chakra-petch-700-italic.woff2 PROPERTIES QT_RESOURCE_ALIAS chakra-petch-700-italic.woff2)
set_source_files_properties(${LCD_FONTS}/OFL-Geist.txt PROPERTIES QT_RESOURCE_ALIAS OFL-Geist.txt)
set_source_files_properties(${LCD_FONTS}/OFL-ChakraPetch.txt PROPERTIES QT_RESOURCE_ALIAS OFL-ChakraPetch.txt)
qt_add_resources(librecorsa-desktop fonts PREFIX /fonts
    FILES ${LCD_FONTS}/geist-mono-variable.woff2 ${LCD_FONTS}/chakra-petch-700-italic.woff2
    ${LCD_FONTS}/OFL-Geist.txt ${LCD_FONTS}/OFL-ChakraPetch.txt)
