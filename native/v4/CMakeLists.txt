# v4: physics V4, upstream's Rust (revision 10) ported line by line. No Qt, SDL or Vulkan here.
add_library(lcd_v4 STATIC
    asphalt.cpp
    asphalt.hpp
    road.cpp
    road.hpp
    tread_patch.cpp
    tread_patch.hpp)
target_include_directories(lcd_v4 PUBLIC ${PROJECT_SOURCE_DIR})
target_link_libraries(lcd_v4 PUBLIC lcd_sim lcd_core)
