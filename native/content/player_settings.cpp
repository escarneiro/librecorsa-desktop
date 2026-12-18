#include "content/player_settings.hpp"

#include <nlohmann/json.hpp>

#include <array>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <system_error>

namespace lcd {

namespace {

using Json = nlohmann::ordered_json;

/// The web's `CameraMode`s (types/f1.ts) but "free", which is never saved
constexpr std::array kDrivingViews{"chase_close", "chase",   "chase_far", "chase_low",  "tv_pod",  "cockpit_shoulder",
                                   "cockpit",     "dash",    "nose",      "helicopter", "tv_side"};

/// Not a document of fields: null, a number, a list... (`isObj`)
bool isObject(const Json& v) { return v.is_object(); }

const Json* field(const Json& object, const char* key) {
    if (!isObject(object))
        return nullptr;
    const auto found = object.find(key);
    return found == object.end() ? nullptr : &*found;
}

PlayerSettings parsed(const Json& raw) {
    PlayerSettings settings;
    if (!isObject(raw))
        return settings;
    if (const Json* camera = field(raw, "camera"); camera && camera->is_string() &&
                                                    isDrivingCameraMode(camera->get<std::string>()))
        settings.camera = camera->get<std::string>();
    // parseWheel: `bool(v.ffbEnabled, d.ffbEnabled)` of an object, the defaults otherwise
    if (const Json* wheel = field(raw, "wheel"))
        if (const Json* on = field(*wheel, "ffbEnabled"); on && on->is_boolean())
            settings.ffbEnabled = on->get<bool>();
    // parseInterface: `oneOf(units.speed, ["kmh", "mph"], "kmh")`
    if (const Json* ui = field(raw, "ui"))
        if (const Json* units = field(*ui, "units"))
            if (const Json* speed = field(*units, "speed");
                speed && speed->is_string() && (*speed == "kmh" || *speed == "mph"))
                settings.speedUnit = speed->get<std::string>();
    return settings;
}

/// The file's document, null when there is none
Json read(const std::filesystem::path& path, std::string& problem) {
    std::ifstream in(path, std::ios::binary);
    if (!in)
        return nullptr;
    std::stringstream text;
    text << in.rdbuf();
    try {
        return Json::parse(text.str());
    } catch (const Json::parse_error& e) {
        problem = path.string() + " isn't JSON (" + e.what() + "): the settings are the defaults";
        return nullptr;
    }
}

/// The member `key` of `object` as an object, made one if it is missing or something else
Json& objectAt(Json& object, const char* key) {
    Json& member = object[key];
    if (!member.is_object())
        member = Json::object();
    return member;
}

} // namespace

bool isDrivingCameraMode(const std::string& mode) {
    for (const char* view : kDrivingViews)
        if (mode == view)
            return true;
    return false;
}

PlayerSettings parsePlayerSettings(const std::string& text) {
    try {
        return parsed(Json::parse(text));
    } catch (const Json::parse_error&) {
        return {};
    }
}

PlayerSettings SettingsFile::load() {
    problem_.clear();
    return parsed(read(path_, problem_));
}

void SettingsFile::save(const PlayerSettings& settings) {
    std::string unreadable;
    Json doc = read(path_, unreadable);
    std::error_code error;
    if (!unreadable.empty()) {
        // Not ours to throw away: the player may want what was in it
        std::filesystem::rename(path_, std::filesystem::path(path_) += ".unreadable", error);
        if (error)
            throw std::runtime_error("Can't move the unreadable " + path_.string() + " aside: " + error.message());
    }
    if (!doc.is_object())
        doc = Json::object();
    if (settings.camera)
        doc["camera"] = *settings.camera;
    else
        doc["camera"] = nullptr;
    objectAt(doc, "wheel")["ffbEnabled"] = settings.ffbEnabled;
    objectAt(objectAt(doc, "ui"), "units")["speed"] = settings.speedUnit;

    std::filesystem::create_directories(path_.parent_path(), error);
    if (error)
        throw std::runtime_error("Can't make " + path_.parent_path().string() + ": " + error.message());
    const std::filesystem::path next = std::filesystem::path(path_) += ".new";
    {
        std::ofstream out(next, std::ios::binary | std::ios::trunc);
        out << doc.dump(2) << '\n';
        out.flush();
        if (!out)
            throw std::runtime_error("Can't write " + next.string());
    }
    std::filesystem::rename(next, path_, error);
    if (error)
        throw std::runtime_error("Can't replace " + path_.string() + ": " + error.message());
}

} // namespace lcd
