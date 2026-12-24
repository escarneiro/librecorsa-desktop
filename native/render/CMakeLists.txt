# render: the Vulkan renderer. No Qt here: the program hands it an instance and a surface.
find_package(Vulkan REQUIRED COMPONENTS glslangValidator)
include(${PROJECT_SOURCE_DIR}/cmake/Shaders.cmake)
include(${PROJECT_SOURCE_DIR}/cmake/Embed.cmake)

add_library(lcd_render STATIC
    air_haze.cpp
    air_haze.hpp
    air_look.cpp
    air_look.hpp
    atmosphere.cpp
    atmosphere.hpp
    attachment.cpp
    attachment.hpp
    barrier.cpp
    barrier.hpp
    buffer.cpp
    buffer.hpp
    bloom.cpp
    bloom.hpp
    camera.cpp
    camera.hpp
    car_reflections.cpp
    car_reflections.hpp
    computed_image.cpp
    contact_shadow.cpp
    contact_shadow.hpp
    computed_image.hpp
    colour_look.cpp
    colour_look.hpp
    daylight.cpp
    daylight.hpp
    depth.hpp
    descriptors.cpp
    descriptors.hpp
    device.cpp
    device.hpp
    environment.cpp
    environment.hpp
    environment_map.cpp
    environment_map.hpp
    gpu_timer.cpp
    glass.cpp
    glass.hpp
    gpu_timer.hpp
    graphics_plan.cpp
    graphics_plan.hpp
    mirror_clock.cpp
    mirror_clock.hpp
    lamp_flares.cpp
    lamp_flares.hpp
    mirror_glass.cpp
    mirror_glass.hpp
    mirror_strip.cpp
    mirror_strip.hpp
    model_view.cpp
    model_view.hpp
    occlusion.cpp
    occlusion.hpp
    overlay.cpp
    overlay.hpp
    picture.cpp
    picture.hpp
    pipeline.cpp
    pipeline.hpp
    rear_view.cpp
    rear_view.hpp
    reflection_pace.cpp
    reflection_pace.hpp
    rendering.cpp
    rendering.hpp
    renderer.cpp
    renderer.hpp
    road_marks.cpp
    road_marks.hpp
    road_surface.cpp
    road_surface.hpp
    sampler.cpp
    sampler.hpp
    scene_format.hpp
    screen_pass.cpp
    screen_pass.hpp
    sky.cpp
    sky.hpp
    sun_cascades.cpp
    sun_cascades.hpp
    sun_glare.cpp
    sun_glare.hpp
    sun_shadow.cpp
    sun_shadow.hpp
    surface_maps.cpp
    surface_maps.hpp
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
    shaders/air.frag
    shaders/air_cube.comp
    shaders/bloom_bright.frag
    shaders/bloom_down.frag
    shaders/bloom_up.frag
    shaders/contact_shadow.frag
    shaders/contact_shadow.vert
    shaders/filter_cube.comp
    shaders/glass_blur.frag
    shaders/glass_down.frag
    shaders/haze.frag
    shaders/lamp_flare.frag
    shaders/lamp_flare.vert
    shaders/mend_cube.comp
    shaders/mirror_glass.frag
    shaders/mirror_glass.vert
    shaders/mirror_strip.frag
    shaders/model.frag
    shaders/model.vert
    shaders/picture.frag
    shaders/picture.vert
    shaders/reflection_table.comp
    shaders/occlusion.frag
    shaders/occlusion_blur.frag
    shaders/road_fade.frag
    shaders/road_marks.frag
    shaders/road_marks.vert
    shaders/shadow.frag
    shaders/shadow.vert
    shaders/sky.frag
    shaders/sky_cube.comp
    shaders/tone_map.frag)
# What air scatters, from tools/atmosphere-reference.ts
lcd_embed(lcd_render atmosphere.bin kAtmosphere)
# The ground seen from nearby, from the web version: scans from Poly Haven (CC0; CREDITS.md)
lcd_embed(lcd_render ../../public/surface/asphalt-nr.jpg kAsphaltDetail)
lcd_embed(lcd_render ../../public/surface/kerb-nr.jpg kKerbDetail)
lcd_embed(lcd_render ../../public/surface/gravel-nr.jpg kGravelDetail)
lcd_embed(lcd_render ../../public/surface/grass-nr.jpg kGrassDetail)
lcd_embed(lcd_render ../../public/surface/concrete-nr.jpg kConcreteDetail)
