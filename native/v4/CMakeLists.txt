# v4: physics V4, upstream's Rust (revision 10) ported line by line. No Qt, SDL or Vulkan here.
add_library(lcd_v4 STATIC
    asphalt.cpp
    asphalt.hpp
    belt.cpp
    belt.hpp
    brush.cpp
    brush.hpp
    flat_spot.cpp
    flat_spot.hpp
    road.cpp
    road.hpp
    rust.hpp
    slide.cpp
    slide.hpp
    tread_patch.cpp
    tread_patch.hpp
    tyre_heat.cpp
    tyre_heat.hpp
    tyre_water.cpp
    tyre_water.hpp)
target_include_directories(lcd_v4 PUBLIC ${PROJECT_SOURCE_DIR})
target_link_libraries(lcd_v4 PUBLIC lcd_sim lcd_core)
