#pragma once

#include <filesystem>
#include <optional>
#include <string>

/// The player's settings, kept between runs in a file of the web version's own layout (its `PlayerSettings`, which
/// the browser keeps under `bugesera.settings.v1`): the fields this program has so far, read with the web's rules
/// (`parsePlayerSettings`), and every other field of the file left as it is.
namespace lcd {

struct PlayerSettings {
    /// The driving view (`camera`): one of the web's `CameraMode`s but "free", or none for the car's own
    std::optional<std::string> camera;
    /// Force feedback on a wheel (`wheel.ffbEnabled`)
    bool ffbEnabled = false;
    /// "kmh" or "mph" (`ui.units.speed`)
    std::string speedUnit = "kmh";

    bool operator==(const PlayerSettings&) const = default;
};

/// The settings in a file's text: the web's defaults for whatever is missing or not of its kind
PlayerSettings parsePlayerSettings(const std::string& text);

/// The web's driving views, those `camera` may name (`isDrivingCameraMode`)
bool isDrivingCameraMode(const std::string& mode);

/// The settings file
class SettingsFile {
public:
    explicit SettingsFile(std::filesystem::path path) : path_(std::move(path)) {}

    /// What it holds, the defaults where there is no file or it can't be read (no exception)
    PlayerSettings load();
    /// Writes them into the file, keeping its other fields. Whole or not at all: through a file beside it, then
    /// renamed. A file that wasn't JSON is first moved aside, to `settings.json.unreadable`.
    /// @throws std::runtime_error when it can't be written
    void save(const PlayerSettings& settings);

    const std::filesystem::path& path() const { return path_; }
    /// What went wrong on the last load, if anything (to tell the player)
    const std::string& problem() const { return problem_; }

private:
    std::filesystem::path path_;
    std::string problem_;
};

} // namespace lcd
