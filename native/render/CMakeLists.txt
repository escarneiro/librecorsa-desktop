# render: the Vulkan renderer. No Qt here: the program hands it an instance and a surface.
find_package(Vulkan REQUIRED COMPONENTS glslangValidator)
include(${PROJECT_SOURCE_DIR}/cmake/Shaders.cmake)

add_library(lcd_render STATIC
    attachment.cpp
    attachment.hpp
    barrier.cpp
    barrier.hpp
    buffer.cpp
    buffer.hpp
    camera.cpp
    camera.hpp
    computed_image.cpp
    computed_image.hpp
    daylight.cpp
    daylight.hpp
    depth.hpp
    descriptors.cpp
    descriptors.hpp
    device.cpp
    device.hpp
    environment.cpp
    environment.hpp
    gpu_timer.cpp
    glass.cpp
    glass.hpp
    gpu_timer.hpp
    model_view.cpp
    model_view.hpp
    overlay.cpp
    overlay.hpp
    pipeline.cpp
    pipeline.hpp
    rendering.cpp
    rendering.hpp
    renderer.cpp
    renderer.hpp
    scene_format.hpp
    sky.cpp
    sky.hpp
    swapchain.cpp
    swapchain.hpp
    texture_image.cpp
    texture_image.hpp
    tone_map.cpp
    tone_map.hpp
    upload.cpp
    upload.hpp
    vulkan.cpp
    vulkan.hpp)
target_include_directories(lcd_render PUBLIC ${PROJECT_SOURCE_DIR})
target_link_libraries(lcd_render PUBLIC lcd_content lcd_options Vulkan::Vulkan)
lcd_add_shaders(lcd_render
    shaders/filter_cube.comp
    shaders/glass_blur.frag
    shaders/glass_down.frag
    shaders/model.frag
    shaders/model.vert
    shaders/picture.vert
    shaders/reflection_table.comp
    shaders/sky.frag
    shaders/sky_cube.comp
    shaders/tone_map.frag)
