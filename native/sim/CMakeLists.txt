# sim: physics, cars and circuits. No Qt, SDL or Vulkan here.
add_library(lcd_sim STATIC
    brush_tyre.cpp
    brush_tyre.hpp
    car_pose.hpp
    chase_camera.cpp
    chase_camera.hpp
    contact_patch.cpp
    contact_patch.hpp
    ground.hpp
    track.cpp
    track.hpp
    track_data.cpp
    track_data.hpp
    tyre.cpp
    tyre.hpp
    tyre_data.hpp
    tyre_heat.cpp
    tyre_heat.hpp
    tyre_load.cpp
    tyre_load.hpp
    tyre_pressure.hpp
    tyre_slip.cpp
    tyre_slip.hpp
    tyre_wear.cpp
    tyre_wear.hpp
    wet_tyre.cpp
    wet_tyre.hpp)
target_link_libraries(lcd_sim PUBLIC lcd_core lcd_options)
