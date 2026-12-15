# render: the Vulkan renderer. No Qt here: the program hands it an instance and a surface.
find_package(Vulkan REQUIRED)

add_library(lcd_render STATIC
    device.cpp
    device.hpp
    renderer.cpp
    renderer.hpp
    swapchain.cpp
    swapchain.hpp
    vulkan.cpp
    vulkan.hpp)
target_include_directories(lcd_render PUBLIC ${PROJECT_SOURCE_DIR})
target_link_libraries(lcd_render PUBLIC lcd_options Vulkan::Vulkan)
