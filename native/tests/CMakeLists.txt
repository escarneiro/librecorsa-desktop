add_executable(lcd_tests
    exact_math_test.cpp
    frame_pacer_test.cpp
    jsmath_test.cpp
    main.cpp
    strict_fp_test.cpp
    system_load_test.cpp
    vector_test.cpp)
# SYSTEM: our warnings are not for other people's code
target_include_directories(lcd_tests SYSTEM PRIVATE ${PROJECT_SOURCE_DIR}/third_party)
find_package(nlohmann_json REQUIRED CONFIG)
target_link_libraries(lcd_tests PRIVATE lcd_core nlohmann_json::nlohmann_json)
target_compile_definitions(lcd_tests PRIVATE LCD_REPOSITORY="${PROJECT_SOURCE_DIR}/..")

add_test(NAME unit COMMAND lcd_tests)

add_executable(lcd_sim_tests
    chassis_test.cpp
    ffb_test.cpp
    flags_test.cpp
    main.cpp
    tyre_test.cpp)
target_include_directories(lcd_sim_tests SYSTEM PRIVATE ${PROJECT_SOURCE_DIR}/third_party)
target_link_libraries(lcd_sim_tests PRIVATE lcd_sim)
add_test(NAME sim COMMAND lcd_sim_tests)

if(LCD_BUILD_APP)
    add_executable(lcd_audio_tests
        audio_test.cpp
        main.cpp
        car_sound_test.cpp
        made_up_sound.hpp
        other_cars_sound_test.cpp
        clip_plan_test.cpp
        sound_graph_test.cpp
        music_test.cpp
    spotter_test.cpp
        ui_sound_test.cpp)
    target_include_directories(lcd_audio_tests SYSTEM PRIVATE ${PROJECT_SOURCE_DIR}/third_party)
    target_link_libraries(lcd_audio_tests PRIVATE lcd_audio SDL3::SDL3 nlohmann_json::nlohmann_json)
    target_compile_definitions(lcd_audio_tests PRIVATE LCD_REPOSITORY="${PROJECT_SOURCE_DIR}/.."
        LCD_CLIP_REFERENCE="${CMAKE_CURRENT_SOURCE_DIR}/clip_reference.json")
    add_test(NAME audio COMMAND lcd_audio_tests)

    add_executable(lcd_input_tests
        axis_calibration_test.cpp
        controls_test.cpp
        button_actions_test.cpp
        input_capture_test.cpp
        driving_controls_test.cpp
        driving_settings_test.cpp
        force_test.cpp
        headlight_switch_test.cpp
        telemetry_out_test.cpp
        input_test.cpp
        menu_nav_test.cpp
        mfd_test.cpp
        main.cpp
        player_lap_test.cpp)
    target_include_directories(lcd_input_tests SYSTEM PRIVATE ${PROJECT_SOURCE_DIR}/third_party)
    target_link_libraries(lcd_input_tests PRIVATE lcd_content lcd_input SDL3::SDL3 nlohmann_json::nlohmann_json)
    target_compile_definitions(lcd_input_tests PRIVATE LCD_REPOSITORY="${PROJECT_SOURCE_DIR}/..")
    add_test(NAME input COMMAND lcd_input_tests)

    find_package(nlohmann_json REQUIRED CONFIG)
    add_executable(lcd_render_tests
        after_effects_test.cpp
        atmosphere_test.cpp
        camera_test.cpp
        circuit_tiles_test.cpp
        car_particles_test.cpp
        car_reflections_test.cpp
        cloud_march_test.cpp
        clouds_test.cpp
        colour_look_test.cpp
        crowd_look_test.cpp
        daylight_test.cpp
        main.cpp
        graphics_plan_test.cpp
        headlamp_light_test.cpp
        mirrors_shown_test.cpp
        pit_marks_look_test.cpp
        flag_panels_look_test.cpp
        start_lamps_look_test.cpp
        racing_line_look_test.cpp
        rain_look_test.cpp
        reflection_pace_test.cpp
        road_marks_test.cpp
        spray_look_test.cpp
        tyre_spray_test.cpp
        road_beams_test.cpp
        wet_road_test.cpp
        windscreen_look_test.cpp
        sun_cascades_test.cpp)
    target_include_directories(lcd_render_tests SYSTEM PRIVATE ${PROJECT_SOURCE_DIR}/third_party)
    target_compile_definitions(lcd_render_tests PRIVATE LCD_REPOSITORY="${PROJECT_SOURCE_DIR}/..")
    target_link_libraries(lcd_render_tests PRIVATE lcd_render nlohmann_json::nlohmann_json)
    add_test(NAME render COMMAND lcd_render_tests)
endif()

add_executable(lcd_hud_tests
    car_damage_test.cpp
    hud_test.cpp
    hud_map_test.cpp
    hud_mirror_test.cpp
    hud_notices_test.cpp
    input_trace_test.cpp
    lap_card_test.cpp
    lap_telemetry_test.cpp
    layout_parts_test.cpp
    field_rows_test.cpp
    game_layouts_test.cpp
    third_party_test.cpp
    cars_about_test.cpp
    main.cpp
    mfd_sheets_test.cpp
    pit_sheets_test.cpp
    race_feed_test.cpp
    race_control_test.cpp
    race_incidents_test.cpp
    qualifying_words_test.cpp
    start_board_test.cpp
    track_limits_test.cpp
    tyre_card_test.cpp)
target_include_directories(lcd_hud_tests SYSTEM PRIVATE ${PROJECT_SOURCE_DIR}/third_party)
find_package(nlohmann_json REQUIRED CONFIG)
target_link_libraries(lcd_hud_tests PRIVATE lcd_hud lcd_content nlohmann_json::nlohmann_json)
target_compile_definitions(lcd_hud_tests PRIVATE LCD_REPOSITORY="${PROJECT_SOURCE_DIR}/..")
add_test(NAME hud COMMAND lcd_hud_tests)

add_executable(lcd_content_tests
    bindings_test.cpp
    content_catalogue_test.cpp
    car_driver_test.cpp
    car_dash_test.cpp
    car_dents_test.cpp
    car_levels_test.cpp
    other_car_test.cpp
    visible_cars_test.cpp
    car_extras_test.cpp
    car_finish_test.cpp
    car_fumes_test.cpp
    car_lamps_test.cpp
    car_look_test.cpp
    formula_car_test.cpp
    gt3_dash_test.cpp
    headlamps_test.cpp
    car_livery_test.cpp
    car_mirrors_test.cpp
    car_wheels_test.cpp
    car_test.cpp
    circuit_ground_test.cpp
    computer_drivers_test.cpp
    race_test.cpp
    energy_test.cpp
    flap_race_test.cpp
    player_limits_test.cpp
    traffic_test.cpp
    visual_road_test.cpp
    seam_fill_test.cpp
    walls_test.cpp
    own_systems_test.cpp
    pit_road_test.cpp
    pit_run_test.cpp
    podium_test.cpp
    pre_race_show_test.cpp
    qualifying_test.cpp
    pit_stop_test.cpp
    flying_start_test.cpp
    pit_visit_test.cpp
    cars_together_test.cpp
    online_contact_test.cpp
    probe_slope_test.cpp
    drive_probe_test.cpp
    survey_probe_test.cpp
    circuit_model_test.cpp
    content_browser_test.cpp
    crowd_test.cpp
    day_clock_test.cpp
    weather_test.cpp
    puddles_test.cpp
    drive_test.cpp
    driving_camera_test.cpp
    hood_view_test.cpp
    drive_thread_test.cpp
    own_race_test.cpp
    driven_car_test.cpp
    ground_test.cpp
    live_guide_test.cpp
    ktx2_test.cpp
    driver_record_test.cpp
    lap_ghost_test.cpp
    replay_test.cpp
    replayed_drive_test.cpp
    lap_recording_test.cpp
    main.cpp
    model_test.cpp
    city_streets_test.cpp
    scenery_test.cpp
    mod_manifest_test.cpp
    converter_test.cpp
    mod_store_test.cpp
    packed_archive_test.cpp
    hud_parts_test.cpp
    settings_test.cpp
    setup_test.cpp
    share_test.cpp
    track_scenery_test.cpp
    trackside_camera_test.cpp
    tuner_presets_test.cpp
    track_test.cpp
    stand_in_driver_test.cpp
    tyre_seating_test.cpp
    tyre_shape_test.cpp
    vehicle_fields.hpp
    vehicle_test.cpp
    vehicle_trace_test.cpp
    windscreen_test.cpp
    car_wipers_test.cpp
    windscreen_water_test.cpp)
target_include_directories(lcd_content_tests SYSTEM PRIVATE ${PROJECT_SOURCE_DIR}/third_party)
find_package(nlohmann_json REQUIRED CONFIG)
find_package(ZLIB REQUIRED)
find_package(LibArchive 3.8 REQUIRED)
find_package(OpenSSL REQUIRED COMPONENTS Crypto)
target_link_libraries(lcd_content_tests PRIVATE lcd_content lcd_hud lcd_input nlohmann_json::nlohmann_json ZLIB::ZLIB LibArchive::LibArchive
    OpenSSL::Crypto)
file(READ ${PROJECT_SOURCE_DIR}/packaging/content/catalogue-key.txt LCD_CATALOGUE_KEY)
string(STRIP "${LCD_CATALOGUE_KEY}" LCD_CATALOGUE_KEY)
target_compile_definitions(lcd_content_tests PRIVATE LCD_REPOSITORY="${PROJECT_SOURCE_DIR}/.."
    LCD_CATALOGUE_KEY="${LCD_CATALOGUE_KEY}")
add_test(NAME content COMMAND lcd_content_tests)

add_executable(lcd_career_tests
    career_test.cpp
    career_file_test.cpp
    career_view_test.cpp
    show_context_test.cpp
    driven_round_test.cpp
    main.cpp
    round_tally_test.cpp)
target_include_directories(lcd_career_tests SYSTEM PRIVATE ${PROJECT_SOURCE_DIR}/third_party)
target_link_libraries(lcd_career_tests PRIVATE lcd_career nlohmann_json::nlohmann_json)
target_compile_definitions(lcd_career_tests PRIVATE LCD_REPOSITORY="${PROJECT_SOURCE_DIR}/..")
add_test(NAME career COMMAND lcd_career_tests)

add_executable(lcd_net_tests
    car_packet_test.cpp
    main.cpp
    made_up_wire.hpp
    race_desk_test.cpp
    remote_cars_test.cpp
    room_connection_test.cpp
    room_messages_test.cpp
    room_race_test.cpp
    room_test.cpp
    lobby_view_test.cpp
    room_drivers_test.cpp
    room_weather_test.cpp
    shared_road_test.cpp
    watch_focus_test.cpp
    steward_test.cpp)
target_include_directories(lcd_net_tests SYSTEM PRIVATE ${PROJECT_SOURCE_DIR}/third_party)
target_link_libraries(lcd_net_tests PRIVATE lcd_net nlohmann_json::nlohmann_json)
# The app's, which are Qt's too; without the app there is nothing of Qt
find_package(Qt6 QUIET COMPONENTS Core)
if(TARGET Qt6::Core)
    target_sources(lcd_net_tests PRIVATE entry_list_test.cpp ../app/entry_list.cpp)
    target_link_libraries(lcd_net_tests PRIVATE Qt6::Core)
endif()
target_compile_definitions(lcd_net_tests PRIVATE LCD_REPOSITORY="${PROJECT_SOURCE_DIR}/..")
add_test(NAME net COMMAND lcd_net_tests)

# The content server's downloads (app/content_downloads), against a server made up in the test
find_package(Qt6 QUIET COMPONENTS Network)
if(TARGET Qt6::Network)
    add_executable(lcd_download_tests main.cpp content_downloads_test.cpp made_up_signer.hpp made_up_zip.hpp
        ../app/content_downloads.cpp ../app/content_downloads.hpp)
    set_target_properties(lcd_download_tests PROPERTIES AUTOMOC ON)
    target_include_directories(lcd_download_tests SYSTEM PRIVATE ${PROJECT_SOURCE_DIR}/third_party)
    target_link_libraries(lcd_download_tests PRIVATE lcd_content Qt6::Network nlohmann_json::nlohmann_json ZLIB::ZLIB
        OpenSSL::Crypto)
    target_compile_definitions(lcd_download_tests PRIVATE LCD_VERSION="test" LCD_CATALOGUE_KEY="${LCD_CATALOGUE_KEY}")
    add_test(NAME downloads COMMAND lcd_download_tests)
endif()

if(TARGET lcd_online)
    add_executable(lcd_online_tests
        main.cpp
        room_crowd_test.cpp
        room_server.hpp
        rtc_wire_test.cpp)
    target_include_directories(lcd_online_tests SYSTEM PRIVATE ${PROJECT_SOURCE_DIR}/third_party)
    target_link_libraries(lcd_online_tests PRIVATE lcd_online LibDataChannel::LibDataChannel)
    target_compile_definitions(lcd_online_tests PRIVATE LCD_REPOSITORY="${PROJECT_SOURCE_DIR}/..")
    add_test(NAME online COMMAND lcd_online_tests)
endif()

# Physics V4 against upstream's Rust (milestone 14)
add_executable(lcd_v4_tests
    main.cpp
    v4_car_test.cpp
    v4_drive_test.cpp
    v4_plans_test.cpp
    v4_world_test.cpp
    v4_registration_test.cpp
    v4_track_test.cpp
    v4_tyre_test.cpp)
target_include_directories(lcd_v4_tests SYSTEM PRIVATE ${PROJECT_SOURCE_DIR}/third_party)
target_link_libraries(lcd_v4_tests PRIVATE lcd_v4 lcd_content nlohmann_json::nlohmann_json)
target_compile_definitions(lcd_v4_tests PRIVATE LCD_REPOSITORY="${PROJECT_SOURCE_DIR}/..")
add_test(NAME v4 COMMAND lcd_v4_tests)
