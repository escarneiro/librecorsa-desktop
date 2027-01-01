# app: the Qt program
find_package(Qt6 6.9 REQUIRED COMPONENTS Gui Network Quick QuickControls2 ShaderTools)

include(GNUInstallDirs)

add_executable(librecorsa-desktop
    browser_model.cpp
    browser_model.hpp
    content_downloads.cpp
    content_downloads.hpp
    content_paths.cpp
    control_bindings.cpp
    control_bindings.hpp
    content_paths.hpp
    focus_nav.cpp
    garage_model.cpp
    garage_model.hpp
    focus_nav.hpp
    force_test.cpp
    force_test.hpp
    frame_limiter.hpp
    heard_field.cpp
    heard_field.hpp
    hud_editor_model.cpp
    hud_editor_model.hpp
    hud_games.cpp
    hud_games.hpp
    hud_others.cpp
    hud_others.hpp
    hud_model.cpp
    telemetry_sender.cpp
    hud_model.hpp
    hud_tables.cpp
    hud_tables.hpp
    key_codes.cpp
    key_codes.hpp
    line_guide.cpp
    line_guide.hpp
    frame_timings.hpp
    glass_area.cpp
    glass_area.hpp
    input_status.cpp
    telemetry_item.cpp
    telemetry_item.hpp
    telemetry_model.cpp
    telemetry_model.hpp
    input_trace_item.cpp
    input_trace_item.hpp
    pedal_trail_item.cpp
    pedal_trail_item.hpp
    radar_item.cpp
    radar_item.hpp
    input_status.hpp
    loaded_scene.cpp
    loaded_scene.hpp
    ghost_car.cpp
    ghost_car.hpp
    other_cars.cpp
    other_cars.hpp
    main.cpp
    converter.cpp
    converter.hpp
    mfd_model.cpp
    mfd_model.hpp
    mods_model.cpp
    mods_model.hpp
    soundtrack.cpp
    soundtrack.hpp
    entry_list.cpp
    entry_list.hpp
    online_session.cpp
    online_session.hpp
    package_hashes.cpp
    package_hashes.hpp
    program_restart.cpp
    program_restart.hpp
    qml_overlay.cpp
    qml_overlay.hpp
    race_drivers.cpp
    race_drivers.hpp
    race_model.cpp
    watch_model.cpp
    watch_model.hpp
    race_model.hpp
    race_show.cpp
    show_model.cpp
    show_model.hpp
    circuit_stage_item.cpp
    circuit_stage_item.hpp
    rerun.cpp
    race_show.hpp
    rerun.hpp
    career_drive.cpp
    career_drive.hpp
    career_model.cpp
    career_model.hpp
    career_pages.cpp
    career_pages.hpp
    clip_model.cpp
    clip_model.hpp
    clip_writer.hpp
    replay_model.cpp
    replay_model.hpp
    replay_trace_item.cpp
    replay_trace_item.hpp
    render_window.cpp
    render_window.hpp
    room_model.cpp
    room_model.hpp
    scene_controls.cpp
    scene_controls.hpp
    screen_painter.cpp
    screen_painter.hpp
    self_test.cpp
    self_test.hpp
    sound_test.cpp
    sound_test.hpp
    title_content.cpp
    title_content.hpp
    track_painter.cpp
    track_painter.hpp
    ui_cues.cpp
    ui_cues.hpp
    usage_monitor.cpp
    usage_monitor.hpp)
set_target_properties(librecorsa-desktop PROPERTIES AUTOMOC ON)
target_link_libraries(librecorsa-desktop PRIVATE lcd_audio lcd_career lcd_content lcd_core lcd_hud lcd_input lcd_net lcd_render lcd_v4 Qt6::Gui Qt6::Network Qt6::Quick Qt6::QuickControls2)
if(TARGET lcd_online)
    target_link_libraries(librecorsa-desktop PRIVATE lcd_online)
    target_compile_definitions(librecorsa-desktop PRIVATE LCD_ONLINE)
endif()
# Videos of the replay
find_package(Qt6 QUIET OPTIONAL_COMPONENTS Multimedia)
if(TARGET Qt6::Multimedia)
    target_sources(librecorsa-desktop PRIVATE clip_writer.cpp)
    target_link_libraries(librecorsa-desktop PRIVATE Qt6::Multimedia)
else()
    message(WARNING "Qt Multimedia not found (qt6-multimedia-devel): the replay can't be saved as a video")
    target_sources(librecorsa-desktop PRIVATE clip_writer_none.cpp)
endif()
if(WIN32)
    set(LCD_ICON ${PROJECT_SOURCE_DIR}/../launcher/icons/icon.ico)
    configure_file(windows.rc.in windows.rc @ONLY)
    target_sources(librecorsa-desktop PRIVATE windows_start.cpp windows_start.hpp ${CMAKE_CURRENT_BINARY_DIR}/windows.rc)
    target_link_libraries(librecorsa-desktop PRIVATE winmm)
    # No terminal beside its window
    set_target_properties(librecorsa-desktop PROPERTIES WIN32_EXECUTABLE ON)
endif()
# The content server's key, whose signatures the program takes (packaging/content/downloads.py)
file(READ ${PROJECT_SOURCE_DIR}/packaging/content/catalogue-key.txt LCD_CATALOGUE_KEY)
string(STRIP "${LCD_CATALOGUE_KEY}" LCD_CATALOGUE_KEY)
# The content that comes with the program, installed below (see app/content_paths.hpp)
set(LCD_DATA_DIR ${CMAKE_INSTALL_DATADIR}/librecorsa-desktop)
cmake_path(RELATIVE_PATH LCD_DATA_DIR BASE_DIRECTORY ${CMAKE_INSTALL_BINDIR} OUTPUT_VARIABLE LCD_DATA_FROM_BIN)
target_compile_definitions(librecorsa-desktop PRIVATE LCD_VERSION="${PROJECT_VERSION}" LCD_APP_ID="${LCD_APP_ID}"
    QT_NO_CAST_TO_ASCII
    LCD_DATA_FROM_BIN="${LCD_DATA_FROM_BIN}"
    LCD_DEFAULT_CAR="cars/pontiac-bonneville-1958/cars/bonneville-58/bonneville-58.glb"
    LCD_DEFAULT_TRACK="tracks/test_pad/track_data.json"
    # Where the repository is on the computer that built it, for a program run from its build folder
    LCD_SOURCE_CONTENT="${PROJECT_SOURCE_DIR}/../test-content"
    LCD_SOURCE_SHIPPED="${PROJECT_SOURCE_DIR}/../def-content/shipped"
    LCD_SOURCE_RECORDING="${PROJECT_SOURCE_DIR}/traces/test-pad-lap.lctrace"
    LCD_CATALOGUE_KEY="${LCD_CATALOGUE_KEY}")
qt_add_resources(librecorsa-desktop qml PREFIX / FILES qml/Main.qml qml/Hud.qml qml/Mfd.qml qml/PitPill.qml qml/CarFromAbove.qml qml/OpenCarFromAbove.qml qml/DamagePanel.qml qml/DamageAlert.qml qml/RecoveryPrompt.qml qml/LapSummary.qml qml/SuspensionPlate.qml qml/PauseMenu.qml qml/CareerPausePanel.qml qml/CalibrationChip.qml qml/Title.qml
    qml/title/ModsPanel.qml
    qml/title/ConverterCard.qml
    qml/title/PackageShelf.qml
    qml/title/SourceTile.qml
    qml/RaceBoard.qml qml/StartLights.qml qml/LaunchCue.qml
    qml/hud/AccLikeLayout.qml
    qml/hud/HeadToHeadLayout.qml
    qml/hud/IrDashiesLayout.qml
    qml/hud/RaceVisionLayout.qml
    qml/hud/TinyPedalLayout.qml
    qml/hud/RetroLayout.qml
    qml/hud/BlocksLayout.qml
    qml/hud/GrandPrixLayout.qml
    qml/hud/Arc.qml
    qml/hud/BladeLayout.qml
    qml/hud/CircuitMap.qml
    qml/hud/Corner.qml
    qml/hud/CutPlate.qml
    qml/hud/EnduranceLayout.qml
    qml/hud/F1LikeLayout.qml
    qml/hud/GapMove.qml
    qml/hud/Glass.qml
    qml/hud/GtLikeLayout.qml
    qml/hud/Heading.qml
    qml/hud/HudLayout.qml
    qml/hud/Label.qml
    qml/hud/MinimalLayout.qml
    qml/hud/Mono.qml
    qml/hud/PartMove.qml
    qml/hud/PitPanel.qml
    qml/hud/PitWallLayout.qml
    qml/hud/FlapTag.qml
    qml/hud/Plaque.qml
    qml/hud/RacingLineLayout.qml
    qml/hud/Rule.qml
    qml/hud/Slanted.qml
    qml/hud/StartRing.qml
    qml/hud/Tight.qml
    qml/hud/TightLabel.qml
    qml/hud/Tile.qml
    qml/hud/TopDownCar.qml
    qml/hud/TrackMap.qml
    qml/hud/TracksideLayout.qml
    qml/hud/WeatherPlate.qml
    qml/hud/layouts.js
    qml/hud/power.js
    qml/race/QualifyingClock.qml
    qml/show/CardEdge.qml
    qml/show/DriverName.qml
    qml/show/Entrance.qml
    qml/show/GridCard.qml
    qml/show/InfoBar.qml
    qml/show/Pill.qml
    qml/show/PreRaceShow.qml
    qml/show/SceneBug.qml
    qml/show/ShowItem.qml
    qml/show/ShowSheet.qml
    qml/show/Slam.qml
    qml/show/TyreArt.qml
    qml/race/PodiumBoard.qml
    qml/race/PodiumNames.qml
    qml/race/QualifyingGrid.qml
    qml/online/DirectorCard.qml
    qml/online/DriversCard.qml
    qml/online/EntryCard.qml
    qml/online/LobbyRow.qml
    qml/online/LobbySettings.qml
    qml/online/MoreWays.qml
    qml/online/MultiplayerScreen.qml
    qml/online/RaceControlCard.qml
    qml/online/RoomCard.qml
    qml/online/RoomPage.qml
    qml/race/RacePanel.qml
    qml/race/Broadcast.qml
    qml/race/ControlNotice.qml
    qml/race/DriverSilhouette.qml
    qml/race/Flag.qml
    qml/race/FlagNotice.qml
    qml/race/NoticeGlass.qml
    qml/race/OrderWindow.qml
    qml/race/RaceResults.qml
    qml/race/RaceRules.qml
    qml/race/RaceSettingsScreen.qml
    qml/race/Trend.qml
    qml/Kit.qml
    qml/HudEditor.qml
    qml/SeatPanel.qml
    qml/ClipDialog.qml
    qml/ReplayBar.qml
    qml/ReplayHud.qml
    qml/online/WatchHud.qml
    qml/TelemetryScreen.qml
    qml/settings/AxisCalibrator.qml
    qml/settings/BindingRow.qml
    qml/settings/BindingSlot.qml
    qml/settings/BindingStatus.qml
    qml/settings/BindingTable.qml
    qml/settings/FixedKeys.qml
    qml/settings/HudLayoutPicker.qml
    qml/settings/KeyBindings.qml
    qml/settings/MusicShelf.qml
    qml/settings/PadBindings.qml
    qml/settings/DriverTotals.qml
    qml/settings/PadCheck.qml
    qml/settings/PluggedDevices.qml
    qml/settings/PadCurves.qml
    qml/settings/SettingsScreen.qml
    qml/settings/WheelAxes.qml
    qml/settings/WheelAxisRow.qml
    qml/settings/WheelBindings.qml
    qml/settings/padplaces.js
    qml/settings/rows.js
    qml/title/ContentBrowser.qml
    qml/title/CreditsPanel.qml
    qml/title/Facts.qml
    qml/career/Aims.qml
    qml/career/Badges.qml
    qml/career/Bar.qml
    qml/career/CareerCar.qml
    qml/career/CareerScreen.qml
    qml/career/CircuitDialog.qml
    qml/career/DriverChip.qml
    qml/career/Figures.qml
    qml/career/History.qml
    qml/career/Hub.qml
    qml/career/KeepRacing.qml
    qml/career/KeepRacingStrip.qml
    qml/career/Ladder.qml
    qml/career/Medal.qml
    qml/career/MissingNote.qml
    qml/career/ModalSheet.qml
    qml/career/NextRace.qml
    qml/career/PastCareers.qml
    qml/career/PlaceBadge.qml
    qml/career/PreSeason.qml
    qml/career/RaceDone.qml
    qml/career/RaceFields.qml
    qml/career/RoundDebrief.qml
    qml/career/RoundScore.qml
    qml/career/RowButton.qml
    qml/career/Schedule.qml
    qml/career/ScoreLines.qml
    qml/career/Scoring.qml
    qml/career/SeasonDialog.qml
    qml/career/SeasonPage.qml
    qml/career/SeasonTable.qml
    qml/career/SeriesDialog.qml
    qml/career/SeriesGrid.qml
    qml/career/SeriesTile.qml
    qml/career/Sketch.qml
    qml/career/StandingsTable.qml
    qml/career/StartDialogs.qml
    qml/career/TestStrip.qml
    qml/conditions/ConditionsScreen.qml
    qml/conditions/ConditionsSheet.qml
    qml/garage/CompoundGlyph.qml
    qml/garage/GarageScreen.qml
    qml/garage/GarageSheet.qml
    qml/garage/TyreCard.qml
    qml/garage/texts.js
    qml/title/GaragePanel.qml
    qml/title/LiveryPicker.qml
    qml/title/PanelFrame.qml
    qml/title/Swatch.qml
    qml/kit/KitBadges.qml
    qml/kit/KitButtons.qml
    qml/kit/KitChoices.qml
    qml/kit/KitFields.qml
    qml/kit/KitGroup.qml
    qml/kit/KitOverScene.qml
    qml/kit/KitPanel.qml
    qml/kit/KitPrompts.qml
    qml/kit/KitRows.qml
    qml/kit/KitScene.qml
    qml/kit/KitSettings.qml
    qml/kit/KitState.qml
    qml/kit/KitSurfaces.qml
    qml/kit/KitTabs.qml
    qml/kit/KitTypeRoles.qml
    qml/ui/qmldir
    qml/ui/Badge.qml
    qml/ui/BoxShadow.qml
    qml/ui/Button.qml
    qml/ui/ButtonFace.qml
    qml/ui/Card.qml
    qml/ui/ConfirmDialog.qml
    qml/ui/Disclosure.qml
    qml/ui/HeroAction.qml
    qml/ui/Icon.qml
    qml/ui/IconButton.qml
    qml/ui/icons.js
    qml/ui/KeyCap.qml
    qml/ui/LoadingDots.qml
    qml/ui/Logo.qml
    qml/ui/logo/mark.svg
    qml/ui/logo/wordmark.svg
    qml/ui/MediaTile.qml
    qml/ui/Meter.qml
    qml/ui/NavList.qml
    qml/ui/OptionTile.qml
    qml/ui/PadGlyph.qml
    qml/ui/PauseScreen.qml
    qml/ui/PillFace.qml
    qml/ui/PromptBar.qml
    qml/ui/RailRow.qml
    qml/ui/Ring.qml
    qml/ui/Segmented.qml
    qml/ui/Select.qml
    qml/ui/SettingRow.qml
    qml/ui/Sheet.qml
    qml/ui/Slider.qml
    qml/ui/StatusDot.qml
    qml/ui/Stepper.qml
    qml/ui/Tabs.qml
    qml/ui/Print.qml
    qml/ui/TextField.qml
    qml/ui/Toast.qml
    qml/ui/ToastRegion.qml
    qml/ui/Theme.qml
    qml/ui/Toggle.qml
    qml/ui/TrackMeter.qml
    qml/ui/TrackOutline.qml
    qml/ui/UiText.qml
    qml/ui/Well.qml)
# Shaders of the QML parts, as .qsb files beside them
qt_add_shaders(librecorsa-desktop qml-shaders PREFIX / FILES qml/ui/shaders/box_shadow.frag qml/ui/shaders/print.frag qml/kit/kit_scene.frag)
# The HUD's faces, the web version's own (SIL OFL 1.1, licences beside them): Geist Mono, Chakra Petch
set(LCD_FONTS ${PROJECT_SOURCE_DIR}/../src/app/fonts)
set(LCD_FONT_FILES)
foreach(font geist-variable:geist geist-mono-variable:geist-mono chakra-petch-600-italic:chakra-petch-600-italic
        chakra-petch-700-italic:chakra-petch-700-italic)
    string(REPLACE ":" ";" font ${font})
    list(GET font 0 file)
    list(GET font 1 name)
    set(from ${LCD_FONTS}/${file}.woff2)
    if(WIN32)
        # Qt can't read WOFF2 there: unpacked, under the same name
        find_program(LCD_WOFF2_DECOMPRESS woff2_decompress REQUIRED)
        set(copy ${CMAKE_CURRENT_BINARY_DIR}/fonts/${file}.woff2)
        set(unpacked ${CMAKE_CURRENT_BINARY_DIR}/fonts/${file}.ttf)
        add_custom_command(OUTPUT ${unpacked} DEPENDS ${from}
            COMMAND ${CMAKE_COMMAND} -E copy ${from} ${copy}
            COMMAND ${LCD_WOFF2_DECOMPRESS} ${copy} VERBATIM)
        set(from ${unpacked})
    endif()
    set_source_files_properties(${from} PROPERTIES QT_RESOURCE_ALIAS ${name}.woff2)
    list(APPEND LCD_FONT_FILES ${from})
endforeach()
set_source_files_properties(${LCD_FONTS}/OFL-Geist.txt PROPERTIES QT_RESOURCE_ALIAS OFL-Geist.txt)
set_source_files_properties(${LCD_FONTS}/OFL-ChakraPetch.txt PROPERTIES QT_RESOURCE_ALIAS OFL-ChakraPetch.txt)
file(GLOB LCD_HUD_PICTURES CONFIGURE_DEPENDS RELATIVE ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/hud/*.png)
qt_add_resources(librecorsa-desktop hud-pictures PREFIX / FILES ${LCD_HUD_PICTURES})
qt_add_resources(librecorsa-desktop fonts PREFIX /fonts
    FILES ${LCD_FONT_FILES} ${LCD_FONTS}/OFL-Geist.txt ${LCD_FONTS}/OFL-ChakraPetch.txt)

# The menus' sounds (audio/ui/README.md says where they come from)
set(LCD_UI_SOUNDS ${PROJECT_SOURCE_DIR}/audio/ui)
file(GLOB_RECURSE LCD_UI_SOUND_FILES CONFIGURE_DEPENDS ${LCD_UI_SOUNDS}/*.ogg ${LCD_UI_SOUNDS}/*.json)
# They are packed already
qt_add_resources(librecorsa-desktop ui-sounds PREFIX /ui-sounds BASE ${LCD_UI_SOUNDS} FILES ${LCD_UI_SOUND_FILES}
    OPTIONS --no-compress)

install(TARGETS librecorsa-desktop RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
# The test car and circuit, with their licences beside them
install(DIRECTORY ${PROJECT_SOURCE_DIR}/../test-content/cars/pontiac-bonneville-1958
    DESTINATION ${LCD_DATA_DIR}/cars)
install(DIRECTORY ${PROJECT_SOURCE_DIR}/../test-content/tracks/test_pad DESTINATION ${LCD_DATA_DIR}/tracks)

# The tools that turn other games' cars and circuits into packages, for the Mods panel (converter/). Making them takes
# Node.js and the repository's npm packages (npm ci --ignore-scripts); LCD_CONVERTER names a folder made elsewhere with
# `node native/converter/bundle.mjs FOLDER`. With neither, the panel says that this build has none.
set(LCD_CONVERTER "" CACHE PATH "The converter's bundle, made beforehand; empty to make it here where Node.js is")
set(LCD_BUILT_CONVERTER ${LCD_CONVERTER})
if(NOT LCD_CONVERTER)
    set(LCD_BUILT_CONVERTER ${PROJECT_BINARY_DIR}/converter)
    find_program(LCD_NODE node)
    if(LCD_NODE AND EXISTS ${PROJECT_SOURCE_DIR}/../node_modules/esbuild)
        file(GLOB_RECURSE LCD_CONVERTER_FROM CONFIGURE_DEPENDS ${PROJECT_SOURCE_DIR}/converter/*
            ${PROJECT_SOURCE_DIR}/../launcher/converter/* ${PROJECT_SOURCE_DIR}/../scripts/*.py
            ${PROJECT_SOURCE_DIR}/../scripts/*.ts ${PROJECT_SOURCE_DIR}/../scripts/*.mjs
            ${PROJECT_SOURCE_DIR}/../scripts/*.txt)
        add_custom_command(OUTPUT ${LCD_BUILT_CONVERTER}/desktop.json DEPENDS ${LCD_CONVERTER_FROM}
            COMMAND ${LCD_NODE} ${PROJECT_SOURCE_DIR}/converter/bundle.mjs ${LCD_BUILT_CONVERTER}
            COMMENT "Bundling the converter of other games' content" VERBATIM)
        add_custom_target(lcd_converter ALL DEPENDS ${LCD_BUILT_CONVERTER}/desktop.json)
    else()
        message(STATUS "No Node.js or npm packages: the program can't convert other games' content")
    endif()
endif()
target_compile_definitions(librecorsa-desktop PRIVATE LCD_BUILT_CONVERTER="${LCD_BUILT_CONVERTER}")
install(DIRECTORY ${LCD_BUILT_CONVERTER}/ DESTINATION ${LCD_DATA_DIR}/converter OPTIONAL
    PATTERN __pycache__ EXCLUDE)

# The cars and circuits that come with a release aren't in git: its build names a folder of their packages
# (packaging/content/pack.py), and without one the program has only the test content
set(LCD_SHIPPED "" CACHE PATH "The packages sent with the program; empty for none")
if(LCD_SHIPPED)
    install(DIRECTORY ${LCD_SHIPPED}/ DESTINATION ${LCD_DATA_DIR}/shipped)
endif()
