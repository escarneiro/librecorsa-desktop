find_package(nlohmann_json REQUIRED CONFIG)

# Ogg Vorbis files, through the system's libvorbisfile. A build without it reads WAV files only
find_package(PkgConfig QUIET)
if(PkgConfig_FOUND)
    pkg_check_modules(VORBISFILE QUIET IMPORTED_TARGET vorbisfile)
endif()
if(NOT VORBISFILE_FOUND)
    message(WARNING "libvorbisfile not found (libvorbis-devel): Ogg Vorbis sound files can't be read, the cars' "
                    "sound banks among them")
endif()

# audio: sound out through SDL3, and the small Web Audio the car's sound is played by. No Qt here, and SDL opens
# no window.
add_library(lcd_audio STATIC
    car_sound.cpp
    car_sound.hpp
    car_sound_files.cpp
    car_sound_files.hpp
    car_sound_player.cpp
    car_sound_player.hpp
    compressor.cpp
    compressor.hpp
    gap_counter.hpp
    nodes.cpp
    nodes.hpp
    output.cpp
    output.hpp
    param.cpp
    param.hpp
    sound_bank.cpp
    sound_bank.hpp
    sound_buffer.hpp
    sound_file.cpp
    sound_file.hpp
    sound_graph.cpp
    sound_graph.hpp
    sound_random.hpp
    tone.cpp
    tone.hpp)
target_include_directories(lcd_audio PUBLIC ${PROJECT_SOURCE_DIR})
target_link_libraries(lcd_audio PUBLIC lcd_options lcd_core PRIVATE SDL3::SDL3 nlohmann_json::nlohmann_json $<$<BOOL:${VORBISFILE_FOUND}>:PkgConfig::VORBISFILE>)
target_compile_definitions(lcd_audio PRIVATE LCD_HAVE_VORBIS=$<BOOL:${VORBISFILE_FOUND}>)

# The web's fallback engine loops (the project's own, AGPL-3.0), for a car without a bank of its own
lcd_embed(lcd_audio ../../public/audio/f1_real_v6_low.wav kLoopLow)
lcd_embed(lcd_audio ../../public/audio/f1_real_mid_bark.wav kLoopMid)
lcd_embed(lcd_audio ../../public/audio/f1_real_high_roar.wav kLoopHigh)
lcd_embed(lcd_audio ../../public/audio/f1_real_top_scream.wav kLoopTop)
lcd_embed(lcd_audio ../../public/audio/f1_real_overrun.wav kLoopOverrun)
