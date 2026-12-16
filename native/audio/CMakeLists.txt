# audio: sound out through SDL3. No Qt here, and SDL opens no window.
add_library(lcd_audio STATIC
    gap_counter.hpp
    output.cpp
    output.hpp
    tone.cpp
    tone.hpp)
target_include_directories(lcd_audio PUBLIC ${PROJECT_SOURCE_DIR})
target_link_libraries(lcd_audio PUBLIC lcd_options PRIVATE SDL3::SDL3)
