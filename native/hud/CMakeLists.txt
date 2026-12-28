# hud: what the HUD shows, worked out as the web version's does. No Qt, SDL or Vulkan here: the app draws it.
add_library(lcd_hud STATIC
    blade.cpp
    blade.hpp
    damage_words.cpp
    damage_words.hpp
    frame_rate.hpp
    hud_map.cpp
    hud_map.hpp
    hud_format.cpp
    hud_format.hpp
    hud_mirror.cpp
    hud_mirror.hpp
    hud_notices.cpp
    hud_notices.hpp
    cars_about.cpp
    cars_about.hpp
    input_trace.cpp
    lap_card.cpp
    layout_parts.cpp
    layout_parts.hpp
    lap_card.hpp
    suspension_card.cpp
    suspension_card.hpp
    tyre_advice.cpp
    tyre_advice.hpp
    input_trace.hpp
    mfd_sheets.cpp
    mfd_sheets.hpp
    pit_sheets.cpp
    pit_sheets.hpp
    podium_board.cpp
    podium_board.hpp
    race_control.cpp
    race_control.hpp
    race_feed.cpp
    race_feed.hpp
    qualifying_words.cpp
    qualifying_words.hpp
    race_tables.cpp
    race_tables.hpp
    shift_beep.hpp
    start_board.cpp
    start_board.hpp
    tyre_card.cpp
    tyre_card.hpp)
target_include_directories(lcd_hud PUBLIC ${PROJECT_SOURCE_DIR})
target_link_libraries(lcd_hud PUBLIC lcd_sim)
