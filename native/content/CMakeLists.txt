# content: cars, tracks and what else the game reads from files. No Qt, SDL or Vulkan here.
find_package(meshoptimizer REQUIRED CONFIG)
find_package(nlohmann_json REQUIRED CONFIG)
# The web's text rules (search folding, localeCompare), as V8 does them
find_package(ICU REQUIRED COMPONENTS uc i18n)
find_package(PkgConfig REQUIRED)
find_package(ZLIB REQUIRED)
# Older ones read few RAR 4 archives ("Parsing filters is unsupported")
find_package(LibArchive 3.8 REQUIRED)
pkg_check_modules(LCD_WEBP REQUIRED IMPORTED_TARGET libwebp)
# The content server's catalogue is checked by its Ed25519 signature (content_catalogue.cpp): OpenSSL 3 or
# LibreSSL, whose libcrypto Qt's TLS and libdatachannel bring along anyway
find_package(OpenSSL REQUIRED COMPONENTS Crypto)
find_path(LCD_STB_DIR stb_image.h PATH_SUFFIXES stb REQUIRED DOC "Folder of stb_image.h")

# Apart, as our warnings are not for other people's code
add_library(lcd_stb_image STATIC stb_image.cpp)
target_include_directories(lcd_stb_image SYSTEM PUBLIC ${LCD_STB_DIR})

add_library(lcd_content STATIC
    bindings.cpp
    bindings.hpp
    body_floor.cpp
    hood_view.cpp
    hud_parts.cpp
    hud_parts.hpp
    circuit_ground.cpp
    circuit_ground.hpp
    circuit_model.cpp
    circuit_model.hpp
    body_floor.hpp
    hood_view.hpp
    car_driver.cpp
    car_driver.hpp
    car_finish.cpp
    car_finish.hpp
    car_dash.cpp
    car_dash.hpp
    car_fumes.cpp
    car_fumes.hpp
    car_lamps.cpp
    car_lamps.hpp
    cabin.cpp
    cabin.hpp
    formula_car.cpp
    formula_car.hpp
    car_look.cpp
    car_look.hpp
    car_mirrors.cpp
    car_mirrors.hpp
    car_livery.cpp
    car_livery.hpp
    car_dents.cpp
    car_dents.hpp
    car_levels.cpp
    car_levels.hpp
    car_extras.cpp
    car_extras.hpp
    car_file.cpp
    car_file.hpp
    car_patch.cpp
    car_patch.hpp
    car_rig.cpp
    car_rig.hpp
    car_signals.cpp
    car_wheels.cpp
    car_wheels.hpp
    car_signals.hpp
    content_browser.cpp
    content_browser.hpp
    content_catalogue.cpp
    content_catalogue.hpp
    converter_output.cpp
    converter_output.hpp
    convertible.cpp
    convertible.hpp
    crowd.cpp
    city_streets.cpp
    city_streets.hpp
    scenery.cpp
    scenery.hpp
    crowd.hpp
    flag_posts.cpp
    flag_posts.hpp
    marshal_stations.cpp
    marshal_stations.hpp
    dash_page.cpp
    dash_page.hpp
    gt3_dash.cpp
    gt3_dash.hpp
    extfx_values.cpp
    extfx_values.hpp
    game_content.cpp
    game_content.hpp
    image.cpp
    image.hpp
    garage_file.cpp
    garage_file.hpp
    json_numbers.cpp
    car_wipers.cpp
    car_wipers.hpp
    clip.cpp
    clip.hpp
    ktx2.cpp
    ktx2.hpp
    json_numbers.hpp
    headlamps.cpp
    headlamps.hpp
    lamp_parts.cpp
    driver_record.cpp
    driver_record.hpp
    js_json.cpp
    js_json.hpp
    driver_name.cpp
    driver_name.hpp
    lap_file.cpp
    lap_file.hpp
    whole_file.cpp
    whole_file.hpp
    lamp_parts.hpp
    locale_text.cpp
    locale_text.hpp
    mod_manifest.cpp
    mod_manifest.hpp
    mod_store.cpp
    mod_store.hpp
    packed_archive.cpp
    packed_archive.hpp
    zip_file.cpp
    zip_file.hpp
    model.cpp
    full_garage.cpp
    full_garage.hpp
    model.hpp
    model_buffers.cpp
    model_buffers.hpp
    player_settings.cpp
    player_settings.hpp
    recorded_drive.cpp
    tuner_presets.cpp
    tuner_presets.hpp
    setup_share.cpp
    setup_share.hpp
    three_tree.cpp
    visual_road.cpp
    seam_fill.cpp
    shadow_casters.cpp
    sight_blockers.cpp
    sight_blockers.hpp
    circuit_walls.cpp
    other_car.cpp
    other_car.hpp
    pit_road.cpp
    three_tree.hpp
    recorded_drive.hpp
    track_file.cpp
    track_file.hpp
    track_scenery.cpp
    stand_in_driver.cpp
    replayed_car.cpp
    replayed_car.hpp
    standing_car.cpp
    standing_car.hpp
    stand_in_driver.hpp
    tyre_look.cpp
    tyre_look.hpp
    tyre_seating.cpp
    tyre_seating.hpp
    windscreen.cpp
    windscreen.hpp
    track_scenery.hpp)
# As the transcoder itself, whose inline functions it shares (third_party/CMakeLists.txt)
set_source_files_properties(ktx2.cpp PROPERTIES COMPILE_DEFINITIONS NDEBUG)
target_include_directories(lcd_content PUBLIC ${PROJECT_SOURCE_DIR})
target_link_libraries(lcd_content
    PUBLIC lcd_options lcd_sim
    PRIVATE lcd_stb_image basisu_transcoder meshoptimizer::meshoptimizer nlohmann_json::nlohmann_json ICU::uc ICU::i18n PkgConfig::LCD_WEBP ZLIB::ZLIB LibArchive::LibArchive OpenSSL::Crypto)
lcd_embed(lcd_content cars/vw-scirocco-gtx.json kScirocco)
lcd_embed(lcd_content cars/nissan-r33-jgtc.json kSkylineR33)
lcd_embed(lcd_content cars/amg-gt3.json kAmgGt3)
lcd_embed(lcd_content cars/lc-gt3.json kLcGt3)
lcd_embed(lcd_content cars/lc-lmdh.json kLcLmdh)
lcd_embed(lcd_content cars/lc25.json kLc25)
lcd_embed(lcd_content cars/lc26.json kLc26)
lcd_embed(lcd_content cars/nissan-r32-jtcc.json kSkylineR32)
lcd_embed(lcd_content cars/v4-cars.json kV4Cars)
lcd_embed(lcd_content cars/stand-in-driver.glb kStandInDriver)
lcd_embed(lcd_content setup-share-cars.json kShareCars)
lcd_embed(lcd_content full-garage.json kFullGarage)
