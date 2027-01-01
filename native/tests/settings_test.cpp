// The settings as the web version reads them (tests/settings_reference.json, from tools/settings-reference.ts), and
// the file they are kept in
#include "content/player_settings.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <cmath>
#include <filesystem>
#include <functional>
#include <fstream>
#include <random>
#include <sstream>
#include <string>

namespace {

const std::filesystem::path kRepository = LCD_REPOSITORY;

using Json = nlohmann::json;

Json reference() {
    std::ifstream in(kRepository / "native/tests/settings_reference.json");
    REQUIRE(in);
    return Json::parse(in);
}

std::string textOf(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    std::stringstream text;
    text << in.rdbuf();
    return text.str();
}

void write(const std::filesystem::path& path, const std::string& text) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out << text;
}

/// A folder of its own under the system's temporary one, gone afterwards
struct Folder {
    std::filesystem::path path;
    Folder() {
        std::random_device random;
        path = std::filesystem::temp_directory_path() / ("lcd-settings-" + std::to_string(random()));
        std::filesystem::create_directories(path);
    }
    ~Folder() {
        std::error_code ignored;
        std::filesystem::remove_all(path, ignored);
    }
    Folder(const Folder&) = delete;
    Folder& operator=(const Folder&) = delete;
};

/// The settings as the program writes them into an empty file: every kept field at its place
Json written(const lcd::PlayerSettings& settings, const std::filesystem::path& folder) {
    const std::filesystem::path path = folder / "written.json";
    std::filesystem::remove(path);
    lcd::SettingsFile(path).save(settings);
    return Json::parse(textOf(path));
}

/// Where two documents part, for the message: the first path whose values differ
std::string firstDifference(const Json& a, const Json& b, const std::string& at = "") {
    if (a.is_object() && b.is_object()) {
        for (const auto& [key, value] : a.items()) {
            if (!b.contains(key))
                return at + "/" + key + " only in the program's";
            if (std::string d = firstDifference(value, b[key], at + "/" + key); !d.empty())
                return d;
        }
        for (const auto& [key, value] : b.items())
            if (!a.contains(key))
                return at + "/" + key + " only in the web's";
        return "";
    }
    return a == b ? "" : at + ": " + a.dump() + " here, " + b.dump() + " in the web's";
}

} // namespace

using namespace lcd;

TEST_CASE("settings are read as the web version reads them") {
    const Json ref = reference();
    for (const Json& view : ref["drivingViews"])
        CHECK(isDrivingCameraMode(view.get<std::string>()));
    for (const char* other : {"free", "around", "orbit", "", "Chase", "chase "})
        CHECK_FALSE(isDrivingCameraMode(other));
    // The web's answers list what differs from its defaults: they go over the defaults as the program writes them
    const Folder folder;
    const Json defaults = written(PlayerSettings{}, folder.path);
    int cases = 0;
    for (const Json& c : ref["cases"]) {
        const std::string text = c["text"].get<std::string>();
        INFO(text);
        const PlayerSettings s = parsePlayerSettings(text);
        Json expected = defaults;
        expected.merge_patch(c["fields"]);
        expected["camera"] = c["camera"];
        // Null is a value there, which a merge takes for "leave it out"
        for (const char* at : {"/padButtons", "/padTuning/pedalSources"})
            if (const Json::json_pointer place(at); c["fields"].contains(place))
                expected[place] = c["fields"][place];
        const std::string difference = firstDifference(written(s, folder.path), expected);
        CHECK_MESSAGE(difference.empty(), difference);
        cases++;
    }
    CHECK(cases >= 2500);
}

TEST_CASE("the port's own bindings are kept in its own part of the file") {
    const Folder folder;
    PlayerSettings mine;
    mine.keys = rebindKey(mine.keys, KeyAction::Usage, 0, "KeyU");
    mine.keyNames = {{"Semicolon", "\u00c7"}};
    mine.padButtons = rebindPadButton(mine.padButtons, PadAction::Handbrake, 5);
    mine.pad.pedals.clutch = PedalSource{false, 4, 0};
    mine.wheel.buttons =
        rebindWheelButton(mine.wheel.buttons, PadAction::Camera, {"1234:abcd", -1, 1, 8}).buttons;
    mine.wheel.buttons[static_cast<std::size_t>(PadAction::Boost)].reset();
    mine.wheel.axes = {.steer = WheelRim{"1234:abcd", 0, 0.03, true},
                       .throttle = WheelAxis{"0eb7:0001", 1, 1.0, -0.9},
                       .brake = WheelAxis{"0eb7:0001", 2, 0.1, 0.4},
                       .clutch = WheelAxis{"0eb7:0001", 0, -1.0, 1.0},
                       .handbrake = WheelAxis{"1234:abcd", 2, -1.0, 0.75}};
    const Json doc = written(mine, folder.path);
    CHECK(doc["desktop"]["keys"]["usage"] == Json::array({"KeyU"}));
    CHECK(doc["keys"]["headlights"] == Json::array({"F9"}));
    CHECK_FALSE(doc["keys"].contains("usage"));
    CHECK(doc["desktop"]["wheelButtons"]["camera"] ==
          Json{{"device", "1234:abcd"}, {"hat", 1}, {"direction", 8}});
    CHECK(doc["desktop"]["wheelButtons"]["boost"].is_null());
    CHECK_FALSE(doc["wheel"].contains("buttons"));
    CHECK(parsePlayerSettings(doc.dump()) == mine);
    // Its defaults, beside keys of the web's: the player's own go first
    const PlayerSettings web = parsePlayerSettings(
        R"({"keys": {"tvCamera": ["F9", "F11", "KeyB"]}, "desktop": {"keys": {"odometer": ["KeyC"]}}})");
    CHECK(keysOf(web.keys, KeyAction::TvCamera) == std::vector<std::string>{"F9", "KeyB"});
    CHECK(keysOf(web.keys, KeyAction::Usage).empty());
    CHECK(keysOf(web.keys, KeyAction::Odometer) == std::vector<std::string>{"KeyC"});
    CHECK(keysOf(web.keys, KeyAction::Camera).empty());
    CHECK(keysOf(web.keys, KeyAction::BoostLatch).empty());
    CHECK(keysOf(web.keys, KeyAction::MfdUp) == std::vector<std::string>{"Equal"});
    CHECK(keysOf(web.keys, KeyAction::Throttle) == std::vector<std::string>{"KeyW"});
    // What isn't a button or a lever is none
    const auto wheelOf = [](const char* text) {
        return parsePlayerSettings(std::string(R"({"desktop": )") + text + "}").wheel;
    };
    CHECK(wheelOf(R"({"wheelButtons": []})").buttons == defaultWheelButtons());
    for (const char* button :
         {R"({"button": 3})", R"({"device": "a", "button": 128})", R"({"device": "a", "button": -1})",
          R"({"device": "a", "hat": 0, "direction": 3})", R"({"device": "a", "hat": 0})", "3"})
        CHECK(wheelOf((std::string(R"({"wheelButtons": {"camera": )") + button + "}}").c_str()).buttons ==
              WheelButtons{});
    CHECK(
        wheelOf(R"({"wheelHandbrake": {"device": "a", "axis": 5, "idle": -3, "full": 1}})").axes.handbrake ==
        WheelAxis{"a", 5, -1.0, 1.0});
    CHECK_FALSE(wheelOf(R"({"wheelHandbrake": {"device": "a", "axis": 5, "full": 1}})").axes.handbrake);
    CHECK_FALSE(wheelOf(R"({"wheelHandbrake": {"axis": 5, "idle": -1, "full": 1}})").axes.handbrake);
    CHECK(wheelOf(R"({"wheelSteer": {"device": "a", "axis": 3, "center": -2, "invert": true}})").axes.steer ==
          WheelRim{"a", 3, -1.0, true});
    CHECK(wheelOf(R"({"wheelSteer": {"device": "a", "axis": 3, "center": 0.1, "invert": 1}})").axes.steer ==
          WheelRim{"a", 3, 0.1, false});
    for (const char* rim :
         {R"({"axis": 3, "center": 0})", R"({"device": "a", "center": 0})", R"({"device": "a", "axis": 3})",
          R"({"device": "a", "axis": -1, "center": 0})", "7"})
        CHECK_FALSE(wheelOf((std::string(R"({"wheelSteer": )") + rim + "}").c_str()).axes.steer);
}

TEST_CASE("a car whose seat isn't moved isn't kept") {
    const PlayerSettings s = parsePlayerSettings(
        R"({"cameraNudges": {"a": {"cockpit": {"up": 0.0001}}, "b": {}, "c": {"dash": {"up": -0.02, "tiltDeg": 90}}}})");
    REQUIRE(s.seats.size() == 1);
    CHECK(s.seats.at("c") == CarSeat{.cockpit = {}, .dash = {.up = -0.02, .tilt = 20.0}});
    PlayerSettings changed;
    CHECK(setSettingField(changed, "cockpitFovDeg", 72.4));
    CHECK(changed.cockpitFieldOfView == 72.0);
    CHECK(setSettingField(changed, "cockpitFovDeg", 0.0));
    CHECK_FALSE(changed.cockpitFieldOfView);
}

TEST_CASE("favourites and recents change as the web's toggleLibraryFavorite and pushLibraryRecent change them") {
    const Json ref = reference();
    const auto listOf = [](const ContentLibrary& lib, const char* group, const char* kind) {
        const bool cars = std::string(kind) == "cars";
        if (std::string(group) == "favorites")
            return cars ? lib.favoriteCars : lib.favoriteCircuits;
        return cars ? lib.recentCars : lib.recentCircuits;
    };
    int steps = 0;
    for (const Json& run : ref["libraryRuns"]) {
        ContentLibrary lib;
        for (std::size_t i = 0; i < run["steps"].size(); i++) {
            const Json& step = run["steps"][i];
            if (step.contains("toggle"))
                lib = toggledFavorite(lib, step["toggle"] == "cars" ? LibraryKind::Cars : LibraryKind::Circuits,
                                      step["ids"].get<std::vector<std::string>>());
            else
                lib = withRecent(lib, step["recent"] == "cars" ? LibraryKind::Cars : LibraryKind::Circuits,
                                 step["id"].get<std::string>());
            const std::string at = std::to_string(i);
            if (!run["after"].contains(at))
                continue;
            const Json& after = run["after"][at];
            for (const char* group : {"favorites", "recent"})
                for (const char* kind : {"cars", "circuits"})
                    REQUIRE(listOf(lib, group, kind) == after[group][kind].get<std::vector<std::string>>());
            steps++;
        }
    }
    CHECK(steps > 300);
}

TEST_CASE("a mod's car and circuit stay in the favourites and recents, unlike the web's") {
    const PlayerSettings s = parsePlayerSettings(R"({"library": {"favorites": {"cars": ["mod:test.pontiac-1958/bonneville-58",
        "mod:a.b/c"], "circuits": ["mod:studio-nove.lakeside/road", "test_pad"]}, "recent": {"cars": ["mod:a:b"],
        "circuits": ["mod:x.y/z w", "mod:x.y/z"]}}})");
    CHECK(s.library.favoriteCars == std::vector<std::string>{"mod:test.pontiac-1958/bonneville-58", "mod:a.b/c"});
    CHECK(s.library.favoriteCircuits == std::vector<std::string>{"mod:studio-nove.lakeside/road", "test_pad"});
    CHECK(s.library.recentCars == std::vector<std::string>{"mod:a:b"});
    CHECK(s.library.recentCircuits == std::vector<std::string>{"mod:x.y/z"});
    const Folder folder;
    SettingsFile file(folder.path / "settings.json");
    file.save(s);
    CHECK(file.load().library == s.library);
}

TEST_CASE("whether the overtake mode works by itself is kept") {
    CHECK(lcd::parsePlayerSettings("{}").autoOvertake);
    CHECK(lcd::parsePlayerSettings(R"({"autoOvertake":"no"})").autoOvertake);
    lcd::PlayerSettings settings = lcd::parsePlayerSettings(R"({"autoOvertake":false})");
    CHECK_FALSE(settings.autoOvertake);
    const Folder folder;
    CHECK(written(settings, folder.path)["autoOvertake"] == false);
}

TEST_CASE("who the player is online, and by which server, is kept") {
    const PlayerSettings usual = parsePlayerSettings("{}");
    CHECK(usual.driverName == "Driver");
    CHECK(usual.roomServer == "wss://librecorsa.org/api");
    CHECK_FALSE(usual.driverNameMadeUp);
    CHECK_FALSE(usual.hideRoomCode);
    CHECK(usual.contentServer == "https://librecorsa-content.edercarneiru1.workers.dev");
    CHECK(usual.downloads);

    const Folder folder;
    SettingsFile file(folder.path / "settings.json");
    // Nobody has a name yet: one is made up
    CHECK(file.load() == usual);
    CHECK(file.nameless());
    PlayerSettings s;
    s.driverName = "Zoë ☂";
    s.driverNameMadeUp = true;
    s.driverNameAsked = true;
    s.roomServer = "ws://192.168.0.4:8787/api";
    s.relay = "turn:relay.example:3478";
    s.relayUser = "me";
    s.relayPassword = "se cret";
    s.hideRoomCode = true;
    s.contentServer = "http://127.0.0.1:8790";
    s.downloads = false;
    file.save(s);
    SettingsFile again(folder.path / "settings.json");
    CHECK(again.load() == s);
    CHECK_FALSE(again.nameless());
    s.driverName = "Driver";
    s.driverNameMadeUp = false;
    again.save(s);
    again.load();
    // Theirs, though it is the usual one
    CHECK_FALSE(again.nameless());

    PlayerSettings changed;
    CHECK(setSettingField(changed, "desktop.roomServer", std::string("wss://a.b/api")));
    CHECK(changed.roomServer == "wss://a.b/api");
    CHECK(setSettingField(changed, "desktop.hideRoomCode", true));
    CHECK(changed.hideRoomCode);
    CHECK(setSettingField(changed, "desktop.contentServer", std::string(" https://x.example/files/ \n")));
    CHECK(changed.contentServer == "https://x.example/files");
    CHECK(setSettingField(changed, "desktop.downloads", false));
    CHECK_FALSE(changed.downloads);
    // Without one there is the usual one
    CHECK(parsePlayerSettings(R"({"desktop": {"roomServer": ""}})").roomServer == usual.roomServer);
    for (const char* wrong : {R"("")", R"("ftp://x")", R"("https://")", R"("x.example")", "7"})
        CHECK(parsePlayerSettings(std::string(R"({"desktop": {"contentServer": )") + wrong + "}}")
                  .contentServer == usual.contentServer);
    CHECK(parsePlayerSettings(R"({"desktop": {"roomServer": 7}})").roomServer == usual.roomServer);
    CHECK(parsePlayerSettings(R"({"desktop": {"relay": "http://x"}})").relay.empty());
    // As typed or pasted, with what doesn't belong
    CHECK(setSettingField(changed, "desktop.roomServer", std::string(" wss://a.b /api\n")));
    CHECK(changed.roomServer == "wss://a.b/api");
    CHECK(setSettingField(changed, "desktop.relayPassword", std::string(255, 'a') + "é"));
    CHECK(changed.relayPassword == std::string(255, 'a'));
    file.save(changed);
    CHECK(file.load().relayPassword == changed.relayPassword);
    CHECK(parsePlayerSettings(R"({"profile": {"name": " <Ana> "}})").driverName == "Ana");
}

TEST_CASE("the car and circuit chosen are kept in the desktop's own keys") {
    PlayerSettings s = parsePlayerSettings(R"({"desktop": {"car": "mod:a.b/c", "track": "test_pad"}})");
    CHECK(s.car == "mod:a.b/c");
    CHECK(s.track == "test_pad");
    // Anything but an id is left out, as in the library
    s = parsePlayerSettings(R"({"desktop": {"car": "mod:a.b/c d", "track": 3}})");
    CHECK_FALSE(s.car);
    CHECK_FALSE(s.track);
    CHECK_FALSE(parsePlayerSettings(R"({"desktop": {"car": ""}})").car);
    CHECK_FALSE(parsePlayerSettings(R"({"desktop": {"car": ")" + std::string(65, 'a') + R"("}})").car);
    CHECK(parsePlayerSettings(R"({"desktop": {"car": ")" + std::string(64, 'a') + R"("}})").car);
    // Not settings to change on the Settings screen
    for (const auto& [name, value] : settingFields(parsePlayerSettings(R"({"desktop": {"car": "x"}})")))
        CHECK(name != "desktop.car");
    PlayerSettings changed;
    CHECK_FALSE(setSettingField(changed, "desktop.car", std::string("x")));
    // Written, beside the window mode, and read back
    const Folder folder;
    SettingsFile file(folder.path / "settings.json");
    PlayerSettings mine;
    mine.car = "mod:test.pontiac-1958/bonneville-58";
    mine.track = "mod:a.b/ring";
    mine.windowMode = "fullscreen";
    file.save(mine);
    CHECK(file.load() == mine);
    // None chosen: none written (a file keeps what it had)
    SettingsFile fresh(folder.path / "fresh.json");
    fresh.save(PlayerSettings{});
    std::ifstream in(folder.path / "fresh.json");
    const nlohmann::json doc = nlohmann::json::parse(in);
    CHECK_FALSE(doc["desktop"].contains("car"));
}

TEST_CASE("the settings file keeps them, and the rest of it") {
    const Folder folder;
    // Folders that aren't there yet: as on a first run
    SettingsFile file(folder.path / "config" / "librecorsa-desktop" / "settings.json");
    CHECK(file.load() == PlayerSettings{});
    CHECK(file.problem().empty());

    PlayerSettings mine;
    mine.camera.emplace("cockpit");
    mine.wheel.ffbEnabled = true;
    mine.wheel.ffbGain = 0.65;
    mine.pad.deadzone = 0.12;
    mine.keyboard.assist.slipLimitMargin = -0.1;
    mine.assistPreset = "pro";
    mine.audio.volume = 0.4;
    mine.speedUnit = "mph";
    file.save(mine);
    CHECK(SettingsFile(file.path()).load() == mine);
    CHECK_FALSE(std::filesystem::exists(std::filesystem::path(file.path()) += ".new"));

    // The port's own view, which isn't one of the web's
    CHECK_FALSE(isDrivingCameraMode("hood"));
    CHECK(setSettingField(mine, "camera", std::string("hood")));
    CHECK_FALSE(setSettingField(mine, "camera", std::string("roof")));
    file.save(mine);
    CHECK(SettingsFile(file.path()).load().camera == "hood");

    // The web's other fields, and fields of the same groups, stay as they were
    write(file.path(), R"({"device":"wheel","camera":"chase","wheel":{"type":"belt_gear","ffbGain":0.8},"ui":{"scale":1.2,"palette":"tritan","units":{"temperature":"f"}},"hud":{"preset":"blade"}})");
    const PlayerSettings read = file.load();
    CHECK(read.camera == "chase");
    CHECK_FALSE(read.wheel.ffbEnabled);
    CHECK(read.wheel.typeChosen);
    CHECK(read.wheel.type == "belt_gear");
    CHECK(read.temperatureUnit == "f");
    mine.camera.reset();
    file.save(mine);
    const Json saved = Json::parse(textOf(file.path()));
    CHECK(saved["device"] == "wheel");
    CHECK(saved["camera"].is_null());
    // A type the program's settings never chose isn't written over the file's
    CHECK(saved["wheel"]["type"] == "belt_gear");
    CHECK(saved["wheel"]["ffbGain"] == 0.65);
    CHECK(saved["wheel"]["ffbEnabled"] == true);
    CHECK(saved["ui"]["scale"] == 1.2);
    CHECK(saved["ui"]["palette"] == "tritan");
    // A field the program keeps is written as the program has it
    CHECK(saved["ui"]["units"]["temperature"] == "c");
    CHECK(saved["ui"]["units"]["speed"] == "mph");
    CHECK(saved["hud"]["preset"] == "blade");
    PlayerSettings typed = mine;
    typed.wheel.type = "belt_gear";
    typed.wheel.typeChosen = true;
    CHECK(file.load() == typed);

    // Groups of the wrong kind are made groups
    write(file.path(), R"({"wheel":true,"ui":[1,2]})");
    file.save(mine);
    CHECK(file.load() == mine);

    // A file that isn't JSON: the defaults, a word on it, and moved aside (not lost) when the settings are saved
    write(file.path(), "{\"camera\":\"nose\",");
    CHECK(file.load() == PlayerSettings{});
    CHECK_FALSE(file.problem().empty());
    file.save(mine);
    CHECK(textOf(std::filesystem::path(file.path()) += ".unreadable") == "{\"camera\":\"nose\",");
    CHECK(file.load() == mine);
    CHECK(file.problem().empty());
}

TEST_CASE("the device to drive with is kept in a key of the desktop version's own") {
    const Folder folder;
    SettingsFile file(folder.path / "settings.json");
    CHECK(PlayerSettings{}.activeDevice == "auto");
    for (const char* choice : {"keyboard", "controller", "wheel", "auto"}) {
        PlayerSettings mine;
        CHECK(setSettingField(mine, "desktop.activeDevice", std::string(choice)));
        file.save(mine);
        CHECK(Json::parse(textOf(file.path()))["desktop"]["activeDevice"] == choice);
        CHECK(file.load().activeDevice == choice);
    }
    PlayerSettings mine;
    CHECK_FALSE(setSettingField(mine, "desktop.activeDevice", std::string("touch")));
    // The web's own says something else
    CHECK(parsePlayerSettings(R"({"device":"keyboard"})").activeDevice == "auto");
}

TEST_CASE("the window mode is kept in a key of the desktop version's own") {
    const Folder folder;
    SettingsFile file(folder.path / "settings.json");
    CHECK(PlayerSettings{}.windowMode == "windowed");
    write(file.path(), R"({"desktop":{"windowMode":"fullscreen","other":3},"ui":{"detail":"advanced"}})");
    PlayerSettings read = file.load();
    CHECK(read.windowMode == "fullscreen");
    read.windowMode = "windowed";
    file.save(read);
    const Json saved = Json::parse(textOf(file.path()));
    CHECK(saved["desktop"]["windowMode"] == "windowed");
    CHECK(saved["desktop"]["other"] == 3);
    // Anything but the two words is the default; and the web's reader, which builds its settings field by field
    // from known keys, never looks at it
    for (const char* text : {R"({"desktop":{"windowMode":"maximised"}})", R"({"desktop":{"windowMode":true}})",
                             R"({"desktop":"fullscreen"})", R"({"windowMode":"fullscreen"})"})
        CHECK(parsePlayerSettings(text).windowMode == "windowed");
    PlayerSettings named;
    CHECK(setSettingField(named, "desktop.windowMode", std::string("fullscreen")));
    CHECK(named.windowMode == "fullscreen");
    CHECK_FALSE(setSettingField(named, "desktop.windowMode", std::string("borderless")));
    CHECK(named.windowMode == "fullscreen");
}

TEST_CASE("settings that can't be written say so") {
    const Folder folder;
    // Its folder is a file
    write(folder.path / "taken", "");
    SettingsFile file(folder.path / "taken" / "settings.json");
    CHECK(file.load() == PlayerSettings{});
    CHECK_THROWS_AS(file.save(PlayerSettings{}), std::runtime_error);
}

TEST_CASE("a wheel set to its type gets the type's own, unless the player set their own (wheelTypePatch)") {
    WheelSettings fresh;
    const WheelSettings belt = withWheelType(fresh, "belt_gear");
    CHECK(belt.type == "belt_gear");
    CHECK(belt.typeChosen);
    CHECK(belt.rotationDeg == 900.0);
    CHECK(belt.steerDeadzone == 0.01);
    CHECK(belt.steerSmoothingS == 0.025);
    CHECK(belt.ffbMinForce == 0.05);
    // Back again
    const WheelSettings direct = withWheelType(belt, "direct_drive");
    CHECK(direct.rotationDeg == 1080.0);
    CHECK(direct.steerDeadzone == 0.0);
    CHECK(direct.steerSmoothingS == 0.0);
    CHECK(direct.ffbMinForce == 0.0);
    // The player's own rotation and minimum force stay; the dead zone and filter are the type's
    WheelSettings own = fresh;
    own.rotationDeg = 540.0;
    own.ffbMinForce = 0.08;
    own.steerDeadzone = 0.15;
    const WheelSettings ownBelt = withWheelType(own, "belt_gear");
    CHECK(ownBelt.rotationDeg == 540.0);
    CHECK(ownBelt.ffbMinForce == 0.08);
    CHECK(ownBelt.steerDeadzone == 0.01);
    // Nothing else changes
    own.ffbGain = 1.7;
    CHECK(withWheelType(own, "belt_gear").ffbGain == 1.7);
}

TEST_CASE("numbers past a double's range are taken as JSON.parse takes them") {
    // Infinity there: no field takes it, so the default (ffbGain's 1); the largest double is clamped (to 2)
    const auto gain = [](const std::string& number) {
        return parsePlayerSettings(R"({"wheel":{"ffbGain":)" + number + R"(},"camera":"nose"})").wheel.ffbGain;
    };
    CHECK(gain("1.7976931348623157e308") == 2.0);
    CHECK(gain("1.7976931348623158e308") == 2.0); // rounds down to the largest
    CHECK(gain("1.8e308") == 1.0);
    CHECK(gain("-1e999") == 1.0);
    CHECK(gain("1E+400") == 1.0);
    // Checked against Node's JSON.parse
    CHECK(gain("0.00001e314") == 1.0);
    CHECK(gain("0.00001e313") == 2.0);
    CHECK(gain(std::string(309, '9')) == 1.0);
    CHECK(gain("1" + std::string(307, '0')) == 2.0);
    // Too small: 0, as JSON.parse makes it
    CHECK(gain("1e-999") == 0.0);
    CHECK(gain("0.5") == 0.5);
    // The rest of the document is read
    CHECK(parsePlayerSettings(R"({"wheel":{"ffbGain":1e999},"camera":"nose"})").camera == "nose");
    // Inside a string it is text, escapes and all
    CHECK(parsePlayerSettings(R"({"x":"1e999 \" 1e999","camera":"nose"})").camera == "nose");
    CHECK(parsePlayerSettings(R"({"camera":"1e999"})").camera == std::nullopt);
}

TEST_CASE("a time of day picked is kept as the web keeps it") {
    const Json picked = reference()["timesPicked"];
    CHECK(picked.size() == 9 * 9 * 8);
    for (const Json& row : picked) {
        CAPTURE(row.dump());
        PlayerSettings settings;
        settings.timeOfDay = row[0].get<std::string>();
        settings.timeOfDayChosen = row[1].get<bool>();
        const auto own = row[2].is_null() ? std::nullopt : std::optional(row[2].get<std::string>());
        CHECK(lcd::timeOfDayOn(settings, own) == row[4].get<std::string>());
        const PlayerSettings next = lcd::withTimeOfDay(settings, row[3].get<std::string>(), own);
        CHECK(next.timeOfDay == row[5].get<std::string>());
        CHECK(next.timeOfDayChosen == row[6].get<bool>());
    }
    CHECK(lcd::withTimeOfDay({}, "evening", std::nullopt) == PlayerSettings{});
}

TEST_CASE("the pieces of music switched off keep the names of the player's own files") {
    const Folder folder;
    write(folder.path / "own.json", R"json({"audio": {"musicOff": ["air", "menu/Água & Fogo (ao vivo)", "", 3, "air"]}})json");
    const PlayerSettings read = lcd::SettingsFile(folder.path / "own.json").load();
    CHECK(read.audio.musicOff == std::vector<std::string>{"air", "menu/Água & Fogo (ao vivo)"});
    lcd::SettingsFile(folder.path / "own.json").save(read);
    CHECK(lcd::SettingsFile(folder.path / "own.json").load().audio.musicOff == read.audio.musicOff);
}

TEST_CASE("settings by name: every field, set by the reader's rules") {
    const PlayerSettings usual;
    const auto fields = settingFields(usual);
    // Every field written to a file is listed, and the view
    const Folder folder;
    const Json doc = written(usual, folder.path);
    std::size_t leaves = 0;
    const std::function<void(const Json&)> count = [&](const Json& j) {
        if (j.is_object())
            for (const auto& [k, v] : j.items())
                count(v);
        else
            leaves++;
    };
    Json settingsOnly = doc;
    settingsOnly.erase("library");
    // What the keys and buttons do is no setting of one value either, nor the car's dials' presets or the pit plans
    for (const char* bindings : {"keys", "padButtons", "tunerPresets"})
        CHECK(settingsOnly.erase(bindings) == 1);
    for (const char* bindings : {"keys", "wheelButtons", "wheelSteer", "wheelThrottle", "wheelBrake",
                                 "wheelClutch", "wheelHandbrake", "pitPlans"})
        CHECK(settingsOnly["desktop"].erase(bindings) == 1);
    CHECK(settingsOnly["padTuning"].erase("pedalSources") == 1);
    // The pieces of music switched off are a list too
    CHECK(settingsOnly["audio"].erase("musicOff") == 1);
    count(settingsOnly);
    // The wheel's type is listed but not written while unchosen; the favourites and recents are lists, not settings
    CHECK(fields.size() == leaves + 1);
    CHECK(doc.contains("library"));
    const auto valueOf = [](const PlayerSettings& s, const std::string& key) {
        for (const auto& [name, value] : settingFields(s))
            if (name == key)
                return value;
        FAIL("no " << key);
        return SettingValue{};
    };
    CHECK(std::get<double>(valueOf(usual, "wheel.ffbGain")) == 1.0);
    CHECK(std::get<std::string>(valueOf(usual, "ui.units.speed")) == "kmh");
    CHECK(std::get<std::string>(valueOf(usual, "camera")).empty());

    PlayerSettings s;
    CHECK(setSettingField(s, "wheel.ffbGain", 1.4));
    CHECK(s.wheel.ffbGain == 1.4);
    // Clamped into the range, as read from a file
    CHECK(setSettingField(s, "padTuning.deadzone", 0.9));
    CHECK(s.pad.deadzone == 0.3);
    CHECK(setSettingField(s, "keyboardTuning.slipLimitMargin", -1.0));
    CHECK(s.keyboard.assist.slipLimitMargin == -0.25);
    CHECK(setSettingField(s, "padTuning.slipLimitMargin", 0.2));
    CHECK(s.pad.assist.slipLimitMargin == 0.03);
    CHECK(setSettingField(s, "keyboardTuning.steerSensitivity", 0.7));
    CHECK(s.keyboard.steerSensitivity == 0.7);
    CHECK(setSettingField(s, "padTuning.steerStick", std::string("right")));
    CHECK(s.pad.steerStick == "right");
    // The pedals make way for it, and come back
    CHECK(s.pad.pedals == pedalSet(PedalSet::Stick, true));
    CHECK(setSettingField(s, "padTuning.steerStick", std::string("left")));
    CHECK(s.pad.pedals == defaultPedals());
    CHECK(setSettingField(s, "padTuning.steerStick", std::string("right")));
    CHECK(setSettingField(s, "graphics.maxVisibleCars", std::string("12")));
    CHECK(s.mostCars == "12");
    CHECK(!setSettingField(s, "graphics.maxVisibleCars", std::string("13")));
    CHECK(s.mostCars == "12");
    CHECK(setSettingField(s, "graphics.maxVisibleCars", std::string("auto")));
    CHECK(s.mostCars == "auto");
    CHECK(setSettingField(s, "graphics.fpsCap", 90.0));
    CHECK(s.fpsCap == 90.0);
    CHECK(setSettingField(s, "audio.muted", true));
    CHECK(s.audio.muted);
    CHECK(setSettingField(s, "ui.detail", std::string("advanced")));
    CHECK(s.detail == "advanced");
    CHECK(setSettingField(s, "camera", std::string("cockpit")));
    CHECK(s.camera == "cockpit");
    CHECK(setSettingField(s, "camera", std::string()));
    CHECK_FALSE(s.camera);
    // A type brings its own, as wheelTypePatch
    CHECK(setSettingField(s, "wheel.type", std::string("belt_gear")));
    CHECK(s.wheel.typeChosen);
    CHECK(s.wheel.rotationDeg == 900.0);
    // Refused: no such field, another kind, a word not its own, not a number
    const PlayerSettings before = s;
    CHECK_FALSE(setSettingField(s, "wheel.nothing", 1.0));
    CHECK_FALSE(setSettingField(s, "wheel.ffbGain", true));
    CHECK_FALSE(setSettingField(s, "graphics.fpsCap", 45.0));
    CHECK_FALSE(setSettingField(s, "ui.units.speed", std::string("knots")));
    CHECK_FALSE(setSettingField(s, "camera", std::string("free")));
    CHECK_FALSE(setSettingField(s, "audio.volume", std::nan("")));
    CHECK_FALSE(setSettingField(s, "wheel", 1.0));
    CHECK(s == before);
    // Every listed field can be set back to what it lists
    PlayerSettings again;
    for (const auto& [name, value] : settingFields(before))
        CHECK_MESSAGE(setSettingField(again, name, value), name);
    CHECK(again == before);
}

TEST_CASE("how strict tyres and rain are goes by the level chosen (SIM_REALISM_LEVELS)") {
    const auto same = [](const RealismLevel& level, double wear, double heat, double wet, bool cold) {
        CHECK(level.physics.tyreWear == wear);
        CHECK(level.physics.tyreHeat == heat);
        CHECK(level.physics.wet == wet);
        CHECK(level.coldStarts == cold);
    };
    same(realismOf("casual"), 0.0, 0.25, 0.5, false);
    same(realismOf("standard"), 1.0, 0.5, 0.75, false);
    same(realismOf("full"), 1.0, 1.0, 1.0, true);
    CHECK(PlayerSettings{}.realism == "full");
}

TEST_CASE("a race's rules go by the player's car, unless the settings pick them") {
    using Scoring = lcd::LimitsRules::Scoring;
    lcd::PlayerSettings settings;
    CHECK(lcd::raceSetup(settings).limits == lcd::LimitsRules{.scoring = Scoring::Points, .allowed = 5});
    CHECK(lcd::raceSetup(settings, "f1").limits ==
          lcd::LimitsRules{.scoring = Scoring::Strikes, .allowed = 4});
    settings.race.rulePreset = "endurance_sprint";
    CHECK(lcd::raceSetup(settings, "f1").limits ==
          lcd::LimitsRules{.scoring = Scoring::Points, .allowed = 5});
    settings.race.rulePreset = "open_wheel";
    CHECK(lcd::raceSetup(settings, "gt3").limits ==
          lcd::LimitsRules{.scoring = Scoring::Strikes, .allowed = 4});
    settings.race.trackLimits = "off";
    CHECK(lcd::raceSetup(settings).limits.scoring == Scoring::Off);
    CHECK_FALSE(lcd::raceSetup(settings).fuel);
    settings.race.fuelUse = true;
    CHECK(lcd::raceSetup(settings).fuel);
    CHECK(lcd::raceSetup(settings).stops == 0);
    settings.race.pitStops = 2.0;
    CHECK(lcd::raceSetup(settings).stops == 2);
    // Two dry compounds: open-wheel rules, whatever the track limits
    CHECK(lcd::raceSetup(settings, "gt3").twoCompounds);
    settings.race.rulePreset = "auto";
    CHECK(lcd::raceSetup(settings, "f1").twoCompounds);
    CHECK(lcd::raceSetup(settings, "fs").twoCompounds);
    CHECK_FALSE(lcd::raceSetup(settings, "gt3").twoCompounds);
}

TEST_CASE("settings: the folder chosen for mods") {
    CHECK_FALSE(lcd::parsePlayerSettings("{}").modFolder);
    CHECK_FALSE(lcd::parsePlayerSettings(R"({"desktop": {"modFolder": ""}})").modFolder);
    CHECK_FALSE(lcd::parsePlayerSettings(R"({"desktop": {"modFolder": 3}})").modFolder);
    const Folder folder;
    write(folder.path / "settings.json", R"({"other": 1})");
    lcd::SettingsFile file(folder.path / "settings.json");
    lcd::PlayerSettings s = file.load();
    file.save(s);
    CHECK_FALSE(Json::parse(textOf(folder.path / "settings.json"))
                    .value("desktop", Json::object())
                    .contains("modFolder"));
    s.modFolder = "/games/my mods é";
    file.save(s);
    CHECK(file.load().modFolder == "/games/my mods é");
    // The usual one again
    s.modFolder.reset();
    file.save(s);
    CHECK_FALSE(file.load().modFolder);
    CHECK(Json::parse(textOf(folder.path / "settings.json"))["other"] == 1);
}

TEST_CASE("the telemetry's port: the F1 games' 20777 of old moves to the default, typed it stays") {
    CHECK(parsePlayerSettings(R"({"wheel": {"telemetryPort": 20777}})").wheel.telemetryPort == 20790.0);
    CHECK(parsePlayerSettings(R"({"wheel": {"telemetryPort": 20777.4}})").wheel.telemetryPort == 20777.0);
    CHECK(parsePlayerSettings(R"({"wheel": {"telemetryPort": 80}})").wheel.telemetryPort == 1024.0);
    PlayerSettings changed;
    CHECK(setSettingField(changed, "wheel.telemetryPort", 20777.0));
    CHECK(changed.wheel.telemetryPort == 20777.0);
}
