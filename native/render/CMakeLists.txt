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
    car_field.cpp
    circuit_tiles.cpp
    scenery_view.cpp
    scenery_view.hpp
    car_field.hpp
    car_reflections.cpp
    car_reflections.hpp
    cloud_cascades.cpp
    cloud_cascades.hpp
    cloud_field.cpp
    cloud_field.hpp
    cloud_recipe.cpp
    cloud_recipe.hpp
    cloud_view.cpp
    cloud_view.hpp
    computed_image.cpp
    contact_shadow.cpp
    contact_shadow.hpp
    computed_image.hpp
    colour_look.cpp
    colour_look.hpp
    crowd_look.cpp
    crowd_look.hpp
    crowd_view.cpp
    crowd_view.hpp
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
    glass_water.cpp
    glass_water.hpp
    gpu_timer.hpp
    graphics_plan.cpp
    graphics_plan.hpp
    mirror_clock.cpp
    mirror_clock.hpp
    falling_rain.cpp
    falling_rain.hpp
    fumes.cpp
    fumes.hpp
    in_picture.hpp
    lamp_flares.cpp
    lamp_flares.hpp
    mirror_glass.cpp
    mirror_glass.hpp
    mirror_strip.cpp
    mirror_strip.hpp
    model_parts.cpp
    model_parts.hpp
    model_view.cpp
    model_view.hpp
    occlusion.cpp
    occlusion.hpp
    overlay.cpp
    overlay.hpp
    part_constants.hpp
    particles.cpp
    particles.hpp
    picture.cpp
    picture.hpp
    picture_taker.cpp
    picture_taker.hpp
    pipeline.cpp
    pipeline.hpp
    rain_look.cpp
    rain_look.hpp
    pit_marks_look.cpp
    pit_marks_look.hpp
    flag_panels_look.cpp
    flag_panels_look.hpp
    start_lamps_look.cpp
    start_lamps_look.hpp
    racing_line.cpp
    racing_line.hpp
    racing_line_look.cpp
    racing_line_look.hpp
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
    road_beams.cpp
    road_beams.hpp
    road_surface.cpp
    road_surface.hpp
    sampler.cpp
    sampler.hpp
    scene_format.hpp
    screen_pass.cpp
    screen_pass.hpp
    sky.cpp
    sky.hpp
    spray.cpp
    spray.hpp
    spray_look.cpp
    spray_look.hpp
    windscreen_look.cpp
    windscreen_look.hpp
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
    table_image.cpp
    table_image.hpp
    texture_image.cpp
    texture_image.hpp
    tone_map.cpp
    tone_map.hpp
    upload.cpp
    upload.hpp
    vulkan.cpp
    vulkan.hpp
    wet_road.cpp
    wet_road.hpp)
target_include_directories(lcd_render PUBLIC ${PROJECT_SOURCE_DIR})
target_link_libraries(lcd_render PUBLIC lcd_content lcd_options Vulkan::Vulkan)
lcd_add_shaders(lcd_render
    shaders/air.frag
    shaders/air_cube.comp
    shaders/beam_cone.frag
    shaders/beam_cone.vert
    shaders/bloom_bright.frag
    shaders/bloom_down.frag
    shaders/bloom_up.frag
    shaders/cloud_from_sun.comp
    shaders/cloud_from_sun_settle.comp
    shaders/cloud_march.comp
    shaders/cloud_over.frag
    shaders/cloud_settle.comp
    shaders/cloud_shade.frag
    shaders/contact_shadow.frag
    shaders/chunk.frag
    shaders/chunk.vert
    shaders/contact_shadow.vert
    shaders/copy.frag
    shaders/filter_cube.comp
    shaders/glass_beads.frag
    shaders/glass_blur.frag
    shaders/glass_down.frag
    shaders/glass_drop.frag
    shaders/glass_drop.vert
    shaders/glass_water.vert
    shaders/fume.frag
    shaders/fume.vert
    shaders/ground_mark.frag
    shaders/ground_mark.vert
    shaders/crowd.frag
    shaders/crowd.vert
    shaders/racing_line.frag
    shaders/racing_line.vert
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
    shaders/puff.frag
    shaders/puff.vert
    shaders/rain.frag
    shaders/rain.vert
    shaders/reflection_table.comp
    shaders/occlusion.frag
    shaders/occlusion_blur.frag
    shaders/road_fade.frag
    shaders/road_marks.frag
    shaders/road_marks.vert
    shaders/shadow.frag
    shaders/shadow.vert
    shaders/side_window_water.frag
    shaders/sky.frag
    shaders/sky_cube.comp
    shaders/spray.frag
    shaders/spray.vert
    shaders/tone_map.frag
    shaders/visor_water.frag
    shaders/windscreen_water.frag)
# For many cars at once (car_field.cpp)
lcd_add_shader_variant(lcd_render coloured.vert shaders/model.vert COLOURS)
lcd_add_shader_variant(lcd_render coloured.frag shaders/model.frag COLOURS)
lcd_add_shader_variant(lcd_render coloured_field.vert shaders/model.vert FIELD COLOURS)
lcd_add_shader_variant(lcd_render coloured_field.frag shaders/model.frag FIELD COLOURS)
lcd_add_shader_variant(lcd_render field.vert shaders/model.vert FIELD)
lcd_add_shader_variant(lcd_render field.frag shaders/model.frag FIELD)
lcd_add_shader_variant(lcd_render field_shadow.vert shaders/shadow.vert FIELD)
lcd_add_shader_variant(lcd_render field_shadow.frag shaders/shadow.frag FIELD)
# For a circuit's scenery (scenery_view.cpp)
lcd_add_shader_variant(lcd_render copies.vert shaders/model.vert COPIES COLOURS)
lcd_add_shader_variant(lcd_render copies.frag shaders/model.frag COPIES COLOURS)
lcd_add_shader_variant(lcd_render copies_shadow.vert shaders/shadow.vert COPIES)
lcd_add_shader_variant(lcd_render copies_shadow.frag shaders/shadow.frag COPIES)
# What air scatters, from tools/atmosphere-reference.ts
lcd_embed(lcd_render atmosphere.bin kAtmosphere)
# What clouds are made of, from tools/cloud-march-reference.ts
lcd_embed(lcd_render clouds.bin kClouds)
# Evenly spread chance, the web version's own
lcd_embed(lcd_render ../../public/sky/blue-noise-128.bin kChances)
# The ground seen from nearby, from the web version: scans from Poly Haven (CC0; CREDITS.md)
lcd_embed(lcd_render ../../public/surface/asphalt-nr.jpg kAsphaltDetail)
lcd_embed(lcd_render ../../public/surface/kerb-nr.jpg kKerbDetail)
lcd_embed(lcd_render ../../public/surface/gravel-nr.jpg kGravelDetail)
lcd_embed(lcd_render ../../public/surface/grass-nr.jpg kGrassDetail)
lcd_embed(lcd_render ../../public/surface/concrete-nr.jpg kConcreteDetail)
