find_package(nlohmann_json REQUIRED CONFIG)

# Ogg Vorbis and Ogg Opus files, through the system's libvorbisfile and libopusfile. A build without them reads WAV
# files only
find_package(PkgConfig QUIET)
if(PkgConfig_FOUND)
    pkg_check_modules(VORBISFILE QUIET IMPORTED_TARGET vorbisfile)
    pkg_check_modules(OPUSFILE QUIET IMPORTED_TARGET opusfile)
endif()
if(NOT VORBISFILE_FOUND)
    message(WARNING "libvorbisfile not found (libvorbis-devel): Ogg Vorbis sound files can't be read, the cars' "
                    "sound banks among them")
endif()
if(NOT OPUSFILE_FOUND)
    message(WARNING "libopusfile not found (opusfile-devel): the menus make no sound")
endif()

# The player's own music: MP3, FLAC, Ogg Vorbis and WAV, read as it plays
find_package(SDL3_sound QUIET CONFIG)
if(NOT SDL3_sound_FOUND)
    message(WARNING "SDL3_sound not found (SDL3_sound-devel): there is no music")
endif()

# audio: sound out through SDL3, and the small Web Audio the car's sound is played by. No Qt here, and SDL opens
# no window.
add_library(lcd_audio STATIC
    bundled_loops.hpp
    car_sound.cpp
    car_sound.hpp
    car_sound_files.cpp
    car_sound_files.hpp
    car_sound_player.cpp
    car_sound_player.hpp
    clip_sound.cpp
    clip_sound.hpp
    compressor.cpp
    compressor.hpp
    contact_rig.cpp
    contact_rig.hpp
    gap_counter.hpp
    granular.cpp
    granular.hpp
    head_responses.cpp
    head_responses.hpp
    music.cpp
    music.hpp
    music_catalog.cpp
    music_catalog.hpp
    music_director.cpp
    music_director.hpp
    music_file.cpp
    music_file.hpp
    music_folder.cpp
    music_folder.hpp
    music_mix.cpp
    music_mix.hpp
    music_player.cpp
    music_player.hpp
    nodes.cpp
    nodes.hpp
    other_cars_sound.cpp
    other_cars_sound.hpp
    output.cpp
    output.hpp
    panner.cpp
    panner.hpp
    param.cpp
    param.hpp
    shaper.cpp
    shaper.hpp
    sound_bank.cpp
    sound_bank.hpp
    sound_buffer.hpp
    sound_file.cpp
    sound_file.hpp
    sound_graph.cpp
    sound_graph.hpp
    sound_random.hpp
    tone.cpp
    tone.hpp
    spotter.cpp
    spotter.hpp
    spotter_clips.cpp
    ui_sound.cpp
    ui_sound.hpp
    ui_sound_player.cpp
    ui_sound_player.hpp)
target_include_directories(lcd_audio PUBLIC ${PROJECT_SOURCE_DIR})
target_link_libraries(lcd_audio PUBLIC lcd_options lcd_core PRIVATE SDL3::SDL3 nlohmann_json::nlohmann_json $<$<BOOL:${VORBISFILE_FOUND}>:PkgConfig::VORBISFILE>
    $<$<BOOL:${OPUSFILE_FOUND}>:PkgConfig::OPUSFILE>
    $<$<BOOL:${SDL3_sound_FOUND}>:SDL3_sound::SDL3_sound>)
target_compile_definitions(lcd_audio PRIVATE LCD_HAVE_VORBIS=$<BOOL:${VORBISFILE_FOUND}>
    LCD_HAVE_OPUS=$<BOOL:${OPUSFILE_FOUND}>
    LCD_HAVE_MUSIC=$<BOOL:${SDL3_sound_FOUND}>)

# The web's fallback engine loops (the project's own, AGPL-3.0), for a car without a bank of its own
lcd_embed(lcd_audio ../../public/audio/f1_real_v6_low.wav kLoopLow)
lcd_embed(lcd_audio ../../public/audio/f1_real_mid_bark.wav kLoopMid)
lcd_embed(lcd_audio ../../public/audio/f1_real_high_roar.wav kLoopHigh)
lcd_embed(lcd_audio ../../public/audio/f1_real_top_scream.wav kLoopTop)
lcd_embed(lcd_audio ../../public/audio/f1_real_overrun.wav kLoopOverrun)
# The spotter's voices, made by adamikoo with Kokoro-82M (Apache-2.0: LICENSE.txt beside them)
foreach(call car_left car_right three_wide clear_left clear_right clear still_there blue_flag)
    lcd_embed(lcd_audio ../../public/audio/spotter/${call}.wav kSpotter_jim_${call})
    foreach(voice clare geoffrey)
        lcd_embed(lcd_audio ../../public/audio/spotter/${voice}/${call}.wav kSpotter_${voice}_${call})
    endforeach()
endforeach()
# How a head hears from each side: Chromium's Composite.flac unpacked, 16 bits, two ears, 44.1 kHz (LICENSE.chromium)
lcd_embed(lcd_audio head_responses.pcm kHeadResponses)
