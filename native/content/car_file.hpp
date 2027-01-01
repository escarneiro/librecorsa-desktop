#pragma once

#include "content/car_look.hpp"
#include "sim/car_data.hpp"

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lcd {

/// Whether the desktop version has this one of the game's cars: `vw-scirocco-gtx`, `nissan-r33-jgtc`,
/// `nissan-r32-jtcc`, `amg-gt3` and `lc-gt3` so far
bool hasOwnCar(std::string_view id);

/// One of the game's own cars, by its id
/// @throws std::runtime_error when there is no such car
CarData ownCar(std::string_view id);

/// A car from a file as those in `content/cars`
/// @throws std::runtime_error when something is wrong with it, or is there that we don't know
CarData wholeCar(std::string_view file);

/// One of the game's own cars with the changes of a mod's `physics.json`
/// @param plan the body's outline, which `mod.json` has; empty for the car's own
/// @throws std::runtime_error with all that is wrong with the file
CarData changedCar(std::string_view id, std::string_view physics, BodyPlan plan = {});

/// What the web's `modSimProfile` finds wrong with a mod's `physics.json` for one of the game's cars, word for word;
/// none when it takes it (the desktop version may still refuse what it can't do yet: `changedCar`)
/// @throws std::runtime_error when there is no such car; nlohmann::json's parse error when the text isn't JSON
std::vector<std::string> physicsFileProblems(std::string_view id, std::string_view physics);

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

/// How a mod's car is shown in the menus, as its mod.json gives it
struct ModCar {
    std::string title;
    /// The web's class id: "road", "gt3", "formula" and so on
    std::string classId;
    /// The game car its physics change, if any
    std::string physicsBase;
    struct Skin {
        std::string name;
        /// Two or three colours, "#rrggbb"
        std::vector<std::string> swatch;
    };
    /// Its liveries, the first the one it wears
    std::vector<Skin> skins;
    /// Only a car of LibreCorsa's own says it
    CarLook look;
};

/// What the menus show of the car a model in a mod's folder belongs to; none for a model outside a mod
/// @throws std::runtime_error when the mod.json is broken
std::optional<ModCar> modCarOf(const std::filesystem::path& model);

/// The car that a model in a mod's folder belongs to, found through the `mod.json` above it. Nothing for a
/// model that isn't in a mod, or that drives as a car of the game's this version doesn't have.
/// @throws std::runtime_error when the mod's files can't be read
std::optional<CarData> carOfModel(const std::filesystem::path& model);

/// A car's garage tables (`tables.garage` of its file) from their JSON object; throws on what it can't read
GarageData garageTablesOf(std::string_view json, const std::string& where);

/// A setup sheet's pages (`sheet` of a JSON object) as those tables have them; throws on what it can't read
std::vector<SetupGroup> setupSheetOf(std::string_view json, const std::string& where);

} // namespace lcd
