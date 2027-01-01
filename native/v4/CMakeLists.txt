# v4: physics V4, upstream's Rust (revision 10) ported line by line. No Qt, SDL or Vulkan here.
add_library(lcd_v4 STATIC
    aero_frame.cpp
    aero_frame.hpp
    asphalt.cpp
    asphalt.hpp
    belt.cpp
    belt.hpp
    brush.cpp
    brush.hpp
    body_outline.cpp
    body_outline.hpp
    brakes.cpp
    brakes.hpp
    car_config.cpp
    car_laws.cpp
    car_laws.hpp
    car_config.hpp
    drive_laws.cpp
    drive_laws.hpp
    flat_spot.cpp
    flat_spot.hpp
    helpers.cpp
    helpers.hpp
    kinematics.cpp
    kinematics.hpp
    lut.cpp
    lut.hpp
    math3d.hpp
    road.cpp
    road_texture.cpp
    road_texture.hpp
    road.hpp
    rust.hpp
    slide.cpp
    slide.hpp
    tread_patch.cpp
    tread_patch.hpp
    tyre_laws.cpp
    tyre_laws.hpp
    tyre_heat.cpp
    tyre_heat.hpp
    tyre_water.cpp
    tyre_water.hpp)
target_include_directories(lcd_v4 PUBLIC ${PROJECT_SOURCE_DIR})
find_package(nlohmann_json REQUIRED CONFIG)
target_link_libraries(lcd_v4 PUBLIC lcd_sim lcd_core PRIVATE nlohmann_json::nlohmann_json)
