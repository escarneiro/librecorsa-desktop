# input: wheels, pedals and gamepads, on SDL3. No Qt here, and SDL never opens a window or takes its events.
add_library(lcd_input STATIC
    controls.cpp
    controls.hpp
    devices.cpp
    devices.hpp
    direction_test.hpp
    force_feedback.cpp
    force_feedback.hpp
    force_limiter.hpp)
target_include_directories(lcd_input PUBLIC ${PROJECT_SOURCE_DIR})
target_link_libraries(lcd_input PUBLIC lcd_options PRIVATE SDL3::SDL3)
