// The settings as the web version reads them (tests/settings_reference.json, from tools/settings-reference.ts), and
// the file they are kept in
#include "content/player_settings.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <filesystem>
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

} // namespace

using namespace lcd;

TEST_CASE("settings are read as the web version reads them") {
    const Json ref = reference();
    for (const Json& view : ref["drivingViews"])
        CHECK(isDrivingCameraMode(view.get<std::string>()));
    for (const char* other : {"free", "around", "orbit", "", "Chase", "chase "})
        CHECK_FALSE(isDrivingCameraMode(other));
    int cases = 0;
    for (const Json& c : ref["cases"]) {
        const std::string text = c["text"].get<std::string>();
        INFO(text);
        const PlayerSettings s = parsePlayerSettings(text);
        if (c["camera"].is_null())
            CHECK_FALSE(s.camera.has_value());
        else
            CHECK(s.camera == c["camera"].get<std::string>());
        CHECK(s.ffbEnabled == c["ffbEnabled"].get<bool>());
        CHECK(s.speedUnit == c["speedUnit"].get<std::string>());
        cases++;
    }
    CHECK(cases > 1000);
}

TEST_CASE("the settings file keeps them, and the rest of it") {
    const Folder folder;
    // Folders that aren't there yet: as on a first run
    SettingsFile file(folder.path / "config" / "librecorsa-desktop" / "settings.json");
    CHECK(file.load() == PlayerSettings{});
    CHECK(file.problem().empty());

    PlayerSettings mine;
    mine.camera = "cockpit";
    mine.ffbEnabled = true;
    mine.speedUnit = "mph";
    file.save(mine);
    CHECK(SettingsFile(file.path()).load() == mine);
    CHECK_FALSE(std::filesystem::exists(std::filesystem::path(file.path()) += ".new"));

    // The web's other fields, and fields of the same groups, stay as they were
    write(file.path(), R"({"device":"wheel","camera":"chase","wheel":{"type":"belt_gear","ffbGain":0.8},"ui":{"scale":1.2,"units":{"temperature":"f"}},"hud":{"preset":"blade"}})");
    const PlayerSettings read = file.load();
    CHECK(read.camera == "chase");
    CHECK_FALSE(read.ffbEnabled);
    mine.camera.reset();
    file.save(mine);
    const Json saved = Json::parse(textOf(file.path()));
    CHECK(saved["device"] == "wheel");
    CHECK(saved["camera"].is_null());
    CHECK(saved["wheel"]["type"] == "belt_gear");
    CHECK(saved["wheel"]["ffbGain"] == 0.8);
    CHECK(saved["wheel"]["ffbEnabled"] == true);
    CHECK(saved["ui"]["scale"] == 1.2);
    CHECK(saved["ui"]["units"]["temperature"] == "f");
    CHECK(saved["ui"]["units"]["speed"] == "mph");
    CHECK(saved["hud"]["preset"] == "blade");
    CHECK(file.load() == mine);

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

TEST_CASE("settings that can't be written say so") {
    const Folder folder;
    // Its folder is a file
    write(folder.path / "taken", "");
    SettingsFile file(folder.path / "taken" / "settings.json");
    CHECK(file.load() == PlayerSettings{});
    CHECK_THROWS_AS(file.save(PlayerSettings{}), std::runtime_error);
}
