#pragma once

#include "audio/car_sound_files.hpp"
#include "audio/car_sound_player.hpp"
#include "content/car_file.hpp"
#include "content/model.hpp"
#include "sim/car_data.hpp"
#include "sim/track.hpp"

#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace lcd {

// A car or a circuit read from its files, ready to be shown and driven. Reading takes a while (models, pictures, a
// sound bank): it may be done on another thread, as nothing here needs the window or the graphics card.

struct LoadedCar {
    /// Its model
    std::filesystem::path file;
    /// The menus' id, "" for a model given by its file alone
    std::string id;
    Model model;
    /// As CarRig takes it
    double bodyDrop = 0.0;
    /// Its physics; none for a model on its own, which can be shown but not driven
    std::optional<CarData> data;
    /// How the menus show it, for a mod's car
    std::optional<ModCar> mod;
    /// What it sounds like, while it can be driven
    std::shared_ptr<const CarSoundFiles> sound;
    CarSoundSource soundSource;
    /// What was left out, such as a sound bank that can't be read, to tell the player
    std::vector<std::string> notes;
};

/// @throws std::exception when the model, or the physics of a mod's car, can't be read
LoadedCar loadCar(const std::filesystem::path& model, std::string id);

struct LoadedTrack {
    /// Its `track_data.json`
    std::filesystem::path file;
    /// The menus' id, "" for a file given alone
    std::string id;
    Track track;
    /// What is drawn of it
    Model scenery;
};

/// @throws std::exception when the circuit's file can't be read
LoadedTrack loadTrackScene(const std::filesystem::path& data, std::string id);

} // namespace lcd
