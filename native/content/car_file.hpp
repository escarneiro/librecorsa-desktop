#pragma once

#include "sim/car_data.hpp"

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace lcd {

/// One of the game's own cars, by its id. Only `vw-scirocco-gtx` so far.
/// @throws std::runtime_error when there is no such car
CarData ownCar(std::string_view id);

/// A car from a file as those in `content/cars`
/// @throws std::runtime_error when something is wrong with it, or is there that we don't know
CarData wholeCar(std::string_view file);

/// One of the game's own cars with the changes of a mod's `physics.json`
/// @param plan the body's outline, which `mod.json` has; empty for the car's own
/// @throws std::runtime_error with all that is wrong with the file
CarData changedCar(std::string_view id, std::string_view physics, BodyPlan plan = {});

/// A mod car's own sound bank, as its mod.json gives it
struct ModSound {
    std::filesystem::path folder;
    /// The rev limiter its bank was recorded for
    double limiterRpm = 0.0;
};

/// The sound bank of a mod's car, from the mod.json in a folder above its model; none for a model outside a mod,
/// or a car that borrows a game car's sound
/// @throws std::runtime_error when the mod.json is broken
std::optional<ModSound> modSoundOf(const std::filesystem::path& model);

/// The car that a model in a mod's folder belongs to, found through the `mod.json` above it. Nothing for a
/// model that isn't in a mod, or whose car is one of the game's unchanged.
/// @throws std::runtime_error when the mod's files can't be read
std::optional<CarData> carOfModel(const std::filesystem::path& model);

} // namespace lcd
