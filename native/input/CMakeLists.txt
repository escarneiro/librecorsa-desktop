# input: wheels, pedals and gamepads, on SDL3, and what the player does with them as the car's input. No Qt
# here, and SDL never opens a window or takes its events.
add_library(lcd_input STATIC
    button_actions.cpp
    button_actions.hpp
    controls.cpp
    controls.hpp
    devices.cpp
    devices.hpp
    direction_test.hpp
    driving.cpp
    driving.hpp
    driving_settings.cpp
    driving_settings.hpp
    force_buzz.cpp
    force_buzz.hpp
    force_feedback.cpp
    force_feedback.hpp
    force_limiter.hpp
    free_look.cpp
    free_look.hpp
    headlight_switch.cpp
    headlight_switch.hpp
    extra_switches.cpp
    extra_switches.hpp
    axis_calibration.cpp
    axis_calibration.hpp
    input_capture.cpp
    input_capture.hpp
    keys_down.cpp
    keys_down.hpp
    menu_pad.cpp
    mfd.cpp
    mfd.hpp
    menu_pad.hpp
    telemetry_out.cpp
    telemetry_out.hpp
    wheel.cpp
    wheel.hpp
    wheel_driver.cpp
    wheel_driver.hpp)
target_include_directories(lcd_input PUBLIC ${PROJECT_SOURCE_DIR})
target_link_libraries(lcd_input PUBLIC lcd_options lcd_sim PRIVATE SDL3::SDL3)
