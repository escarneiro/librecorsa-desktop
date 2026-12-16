# sim: physics, cars and circuits. No Qt, SDL or Vulkan here.
add_library(lcd_sim STATIC
    car_pose.hpp
    chase_camera.cpp
    chase_camera.hpp
    track.cpp
    track.hpp
    track_data.cpp
    track_data.hpp)
target_link_libraries(lcd_sim PUBLIC lcd_core lcd_options)
