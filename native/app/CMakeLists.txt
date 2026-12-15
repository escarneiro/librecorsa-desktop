# app: the Qt program
find_package(Qt6 6.5 REQUIRED COMPONENTS Gui)

add_executable(librecorsa-desktop
    frame_timings.hpp
    main.cpp
    render_window.cpp
    render_window.hpp
    self_test.cpp
    self_test.hpp)
target_link_libraries(librecorsa-desktop PRIVATE lcd_core lcd_render Qt6::Gui)
target_compile_definitions(librecorsa-desktop PRIVATE LCD_VERSION="${PROJECT_VERSION}" QT_NO_CAST_TO_ASCII)
