# content: cars, tracks and what else the game reads from files. No Qt, SDL or Vulkan here.
find_package(meshoptimizer REQUIRED CONFIG)
find_package(nlohmann_json REQUIRED CONFIG)
find_path(LCD_STB_DIR stb_image.h PATH_SUFFIXES stb REQUIRED DOC "Folder of stb_image.h")

# Apart, as our warnings are not for other people's code
add_library(lcd_stb_image STATIC stb_image.cpp)
target_include_directories(lcd_stb_image SYSTEM PUBLIC ${LCD_STB_DIR})

add_library(lcd_content STATIC
    body_floor.cpp
    body_floor.hpp
    car_file.cpp
    car_file.hpp
    car_patch.cpp
    car_patch.hpp
    car_rig.cpp
    car_rig.hpp
    image.cpp
    image.hpp
    model.cpp
    model.hpp
    model_buffers.cpp
    model_buffers.hpp
    player_settings.cpp
    player_settings.hpp
    recorded_drive.cpp
    recorded_drive.hpp
    track_file.cpp
    track_file.hpp
    track_scenery.cpp
    track_scenery.hpp)
target_include_directories(lcd_content PUBLIC ${PROJECT_SOURCE_DIR})
target_link_libraries(lcd_content
    PUBLIC lcd_options lcd_sim
    PRIVATE lcd_stb_image meshoptimizer::meshoptimizer nlohmann_json::nlohmann_json)
lcd_embed(lcd_content cars/vw-scirocco-gtx.json kScirocco)
