#pragma once

#include "audio/car_sound_files.hpp"
#include "audio/car_sound_player.hpp"
#include "content/body_floor.hpp"
#include "content/car_dash.hpp"
#include "content/car_dents.hpp"
#include "content/car_extras.hpp"
#include "content/car_file.hpp"
#include "content/car_levels.hpp"
#include "content/car_livery.hpp"
#include "content/car_mirrors.hpp"
#include "content/car_wheels.hpp"
#include "content/car_wipers.hpp"
#include "content/crowd.hpp"
#include "content/game_content.hpp"
#include "content/headlamps.hpp"
#include "content/model.hpp"
#include "content/scenery.hpp"
#include "content/stand_in_driver.hpp"
#include "content/windscreen.hpp"
#include "net/shared_road.hpp"
#include "render/flag_panels_look.hpp"
#include "render/road_surface.hpp"
#include "render/start_lamps_look.hpp"
#include "sim/car_data.hpp"
#include "sim/mesh_ground.hpp"
#include "sim/track.hpp"
#include "sim/trackside_cameras.hpp"
#include "sim/walls.hpp"

#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace lcd {

// A car or a circuit read from its files, ready to be shown and driven. Reading takes a while (models, pictures, a
// sound bank): it may be done on another thread, as nothing here needs the window or the graphics card.

/// The livery a car is to wear
struct WornLivery {
    /// Its id; "" for a car without any, or a model given by its file alone
    std::string id;
    /// None for the model's own paint
    std::optional<Livery> livery;
};

/// @param kept the livery chosen for each car
WornLivery wornLivery(const ContentCar& car, const CarSkins& kept);

struct LoadedCar {
    /// Its model
    std::filesystem::path file;
    /// The menus' id, "" for a model given by its file alone
    std::string id;
    Model model;
    /// Its instruments, for whose screens the model has pictures and parts of its own
    CarDash dash;
    CarWheels wheels;
    std::optional<StandInDriver> standIn;
    CarMirrors mirrors;
    /// The glass that the driver sees rain on, and what wipes it
    CarGlass glass;
    CarWipers wipers;
    CarExtras extras;
    /// What bends in a hit
    CarDents dents;
    Headlamps headlamps;
    /// As CarRig takes it
    BodySeat seat;
    /// Its physics; none for a model on its own, which can be shown but not driven
    std::optional<CarData> data;
    /// What its liveries change, the one it wears, and that read from its files
    LiverySlots liverySlots;
    std::string skin;
    LiveryPaint paint;
    /// How the menus show it, for a mod's car
    std::optional<ModCar> mod;
    /// What it sounds like, while it can be driven
    std::shared_ptr<const CarSoundFiles> sound;
    CarSoundSource soundSource;
    /// What was left out, such as a sound bank that can't be read, to tell the player
    std::vector<std::string> notes;
};

/// @throws std::exception when the model, or the physics of a mod's car, can't be read
LoadedCar loadCar(const std::filesystem::path& model, std::string id, const WornLivery& worn = {});

/// The cars about the player's that are asked for
struct FieldWish {
    std::size_t cars = 0;
    /// The menus' ids of their models; none for the player's own
    std::vector<std::string> ids;
    /// Traffic::Wish::apart
    std::optional<double> apart{};

    bool operator==(const FieldWish&) const = default;
};

/// One of their models
struct LoadedFieldCar {
    /// None: the player's car
    std::shared_ptr<const LoadedCar> own;
    /// As drawn from farther away
    CarLevels levels;
    /// The liveries they wear: one at least
    std::vector<LiveryPaint> paints;
};

/// @throws std::exception as loadCar does, or for an id that isn't listed or that can't be driven
std::vector<LoadedFieldCar> loadField(const FieldWish& wish, const GameContent& game, const LoadedCar& player);

/// The cars of the other players in a room, as each says what it is
struct LoadedOnline {
    std::vector<LoadedFieldCar> field;
    /// Of each of them: its place in `field` and among that one's liveries
    std::vector<std::pair<std::size_t, std::size_t>> worn;
    /// Whether the model is that very car, not only one that stands in for it
    std::vector<bool> theirs;
};
/// @param player the shown car: listed id and vehicle model
/// @param before models that are there already
/// @throws std::exception as loadCar does
LoadedOnline loadOnline(const std::vector<net::SharedRoad::Look>& looks, const GameContent& game,
                        const LoadedCar& player, const std::vector<std::shared_ptr<const LoadedCar>>& before);

struct LoadedTrack {
    /// Its `track_data.json`
    std::filesystem::path file;
    /// The menus' id, "" for a file given alone
    std::string id;
    Track track;
    /// What is drawn of it
    Model scenery;
    /// What stands beside it in files of its own: forests
    std::vector<Scenery> beside{};
    /// The rubber on its road, and where cars leave more
    RoadPlan road;
    /// The circuit's own model, which `scenery` is; empty when it is made of the samples
    std::filesystem::path model;
    /// What the cars drive on: the ground in the circuit's model (its colliders and surfaces, fitted where the
    /// circuit asks), else none, and they drive on the ground its samples describe
    std::shared_ptr<MeshGround> ground;
    /// Its barriers, read from the model beside its ground (the cars meet them only on it)
    std::shared_ptr<const Walls> walls;
    /// The people in its stands and at its marshal posts
    Crowd crowd;
    /// Its lights for a race
    StartLamps startLamps{};
    /// Where its marshals show flags
    FlagPanels flagPanels{};
    /// The cameras beside it, moved to where they see its road
    std::optional<TracksideStations> stations{};
};

/// The circuit's own model where its data names one (`metadata.mesh.url`, a .glb in its package), made ready as the
/// web's scene builder makes it, and its ground where it has a road collider; else, or when the model can't be read
/// (said on stderr), what is made of its samples
/// @param package the folder the data's files are named from; empty: the data's own folder
/// @throws std::exception when the circuit's file can't be read
LoadedTrack loadTrackScene(const std::filesystem::path& data, std::string id, const std::filesystem::path& package = {});

} // namespace lcd
