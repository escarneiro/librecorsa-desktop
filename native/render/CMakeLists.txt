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
    depth.hpp
    device.cpp
    device.hpp
    gpu_timer.cpp
    gpu_timer.hpp
    model_view.cpp
    model_view.hpp
    overlay.cpp
    overlay.hpp
    pipeline.cpp
    pipeline.hpp
    renderer.cpp
    renderer.hpp
    swapchain.cpp
    swapchain.hpp
    texture_image.cpp
    texture_image.hpp
    upload.cpp
    upload.hpp
    vulkan.cpp
    vulkan.hpp)
target_include_directories(lcd_render PUBLIC ${PROJECT_SOURCE_DIR})
target_link_libraries(lcd_render PUBLIC lcd_content lcd_options Vulkan::Vulkan)
lcd_add_shaders(lcd_render
    shaders/model.frag
    shaders/model.vert
    shaders/overlay.frag
    shaders/overlay.vert)
