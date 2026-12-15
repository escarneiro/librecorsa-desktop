# render: the Vulkan renderer. No Qt here: the program hands it an instance and a surface.
find_package(Vulkan REQUIRED COMPONENTS glslangValidator)
include(${PROJECT_SOURCE_DIR}/cmake/Shaders.cmake)

add_library(lcd_render STATIC
    depth_buffer.cpp
    depth_buffer.hpp
    device.cpp
    device.hpp
    gpu_timer.cpp
    gpu_timer.hpp
    renderer.cpp
    renderer.hpp
    swapchain.cpp
    swapchain.hpp
    triangle.cpp
    triangle.hpp
    vulkan.cpp
    vulkan.hpp)
target_include_directories(lcd_render PUBLIC ${PROJECT_SOURCE_DIR})
target_link_libraries(lcd_render PUBLIC lcd_options Vulkan::Vulkan)
lcd_add_shaders(lcd_render
    shaders/triangle.frag
    shaders/triangle.vert)
