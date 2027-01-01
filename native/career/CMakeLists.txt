# career: the web version's career, its rules and its save. No Qt, SDL or Vulkan here
find_package(nlohmann_json REQUIRED CONFIG)
add_library(lcd_career STATIC
    career.cpp
    career.hpp
    career_file.cpp
    career_file.hpp
    career_pace.cpp
    career_pace.hpp
    career_score.cpp
    career_score.hpp
    career_view.cpp
    career_view.hpp
    catalogue.cpp
    catalogue.hpp
    driven_round.cpp
    driven_round.hpp
    ladder.cpp
    ladder.hpp
    live_round.cpp
    live_round.hpp
    objectives.cpp
    objectives.hpp
    rivals.cpp
    rivals.hpp
    round_record.cpp
    round_record.hpp
    round_tally.cpp
    show_context.cpp
    show_context.hpp
    round_tally.hpp)
lcd_embed(lcd_career catalogue.json kCareerCatalogue)
lcd_embed(lcd_career content_ids.json kCareerContentIds)
target_include_directories(lcd_career PUBLIC ${PROJECT_SOURCE_DIR})
target_link_libraries(lcd_career PUBLIC lcd_sim PRIVATE lcd_content nlohmann_json::nlohmann_json)
