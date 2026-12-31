#include "app/loaded_scene.hpp"

#include "app/track_painter.hpp"
#include "content/body_floor.hpp"
#include "content/cabin.hpp"
#include "content/car_driver.hpp"
#include "content/car_finish.hpp"
#include "content/car_rig.hpp"
#include "content/circuit_ground.hpp"
#include "content/circuit_model.hpp"
#include "content/mod_manifest.hpp"
#include "content/pit_road.hpp"
#include "content/seam_fill.hpp"
#include "content/shadow_casters.hpp"
#include "content/sight_blockers.hpp"
#include "content/track_file.hpp"
#include "content/track_scenery.hpp"
#include "content/visual_road.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <exception>
#include <stdexcept>
#include <utility>

namespace lcd {

WornLivery wornLivery(const ContentCar& car, const CarSkins& kept) {
    const ManifestSkin* skin = wornSkin(car, kept);
    return skin == nullptr ? WornLivery{} : WornLivery{skinId(car, *skin), liveryOf(car, *skin)};
}

LoadedCar loadCar(const std::filesystem::path& model, std::string id, const WornLivery& worn) {
    LoadedCar out;
    out.file = model;
    out.id = std::move(id);
    out.model = loadModel(model);
    finishCar(out.model);
    hideDistantDriver(out.model);
    out.liverySlots = liverySlotsOf(out.model);
    out.skin = worn.id;
    out.paint = readLivery(out.liverySlots, worn.livery);
    out.notes = out.paint.notes;
    // A model on its own is shown as it is
    out.data = carOfModel(model);
    out.mod = modCarOf(model);
    if (out.data)
        out.bodyDrop = floorGap(out.model, *out.data).value_or(0.0);
    const double middle = shapeOf(out.data.value_or(CarData{})).middle;
    out.headlamps = Headlamps(out.model, CarLamps(out.model, middle), out.mod ? out.mod->classId : "road",
                              middle, out.bodyDrop);
    for (const std::size_t cover : out.headlamps.covers())
        out.model.materials[cover].baseColor[3] = kClearCover;
    out.extras = CarExtras(out.model);
    out.dents = CarDents(out.model);
    // These last, as they add to the model
    out.wheels = CarWheels(out.model);
    out.dash = CarDash(out.model, out.data.value_or(CarData{}).revLights);
    out.standIn = StandInDriver::in(out.model);
    if (const std::optional<CarEye> eye = eyeOf(out.model, "cockpit")) {
        out.mirrors = CarMirrors(out.model, eye->position);
        if (cabinRoom(out.mod ? out.mod->classId : "road", eye->position))
            out.glass = carGlass(out.model, eye->position);
        if (out.glass.windscreen)
            out.wipers = CarWipers(out.model, *out.glass.windscreen);
    }
    findCarCasters(out.model);
    if (!out.data)
        return out;
    // The car's own bank, as the web plays it; without one, or with one that can't be read here, the engine loops
    // built into the program
    out.soundSource = {.limiterRpm = out.data->gearbox.limiter, .physicsLimiterRpm = std::nullopt};
    if (const std::optional<ModSound> bank = modSoundOf(model)) {
        try {
            auto files = std::make_shared<CarSoundFiles>(bankFiles(bank->folder));
            for (const std::string& note : files->bank->notes)
                out.notes.push_back("Sound bank: " + note);
            out.soundSource = {.limiterRpm = bank->limiterRpm, .physicsLimiterRpm = out.data->gearbox.limiter};
            out.sound = std::move(files);
        } catch (const std::exception& e) {
            out.notes.push_back(std::string(e.what()) + "\nThe built-in engine sound plays instead.");
        }
    }
    if (!out.sound)
        out.sound = std::make_shared<CarSoundFiles>(bundledLoops());
    return out;
}

std::vector<LoadedFieldCar> loadField(const FieldWish& wish, const GameContent& game, const LoadedCar& player) {
    std::vector<LoadedFieldCar> out;
    if (wish.cars == 0)
        return out;
    const std::size_t models = std::max<std::size_t>(1, wish.ids.size());
    for (std::size_t i = 0; i < std::min(models, wish.cars); i++) {
        LoadedFieldCar& kind = out.emplace_back();
        const ContentCar* listed = game.car(wish.ids.empty() ? player.id : wish.ids[i]);
        if (!wish.ids.empty()) {
            if (listed == nullptr)
                throw std::runtime_error("No car is listed as " + wish.ids[i]);
            if (listed->notDrivable)
                throw std::runtime_error(wish.ids[i] + ": " + *listed->notDrivable);
            kind.own = std::make_unique<LoadedCar>(loadCar(listed->model, listed->id));
        }
        const LoadedCar& car = kind.own ? *kind.own : player;
        kind.levels = carLevels(car.model);
        // No more of them than cars that wear them: each takes room on the graphics card
        const std::size_t wearers = (wish.cars - i + models - 1) / models;
        for (std::size_t s = 0; listed != nullptr && s < std::min(wearers, listed->skins.size()); s++)
            kind.paints.push_back(readLivery(car.liverySlots, liveryOf(*listed, listed->skins[s])));
        if (kind.paints.empty())
            kind.paints.push_back(readLivery(car.liverySlots, std::nullopt));
    }
    return out;
}

namespace {

/// Moved where the circuit's walls, trees and stands leave them a view
TracksideStations stationsOf(const Track& track, const Model& scenery) {
    TracksideStations out(track);
    out.clearViews(track, SightLines(sightBlockers(scenery)));
    return out;
}

} // namespace

LoadedTrack loadTrackScene(const std::filesystem::path& data, std::string id, const std::filesystem::path& package) {
    LoadedTrack out{data, std::move(id), Track(loadTrack(data)), {}, {}, {}, {}, {}, {}};
    out.road = {paintRubberLine(out.track), roadTiles(out.track.samples())};
    if (const std::optional<TrackMesh>& mesh = out.track.data().mesh; mesh && !mesh->url.empty()) {
        try {
            // Only a model of its own package (the web's `resolveModPath`)
            std::string lower = mesh->url;
            std::ranges::transform(lower, lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            if (!isSafeModPath(mesh->url) || !lower.ends_with(".glb"))
                throw std::runtime_error("a circuit names its model by its path in the package (a .glb file), not \"" +
                                         mesh->url + "\"");
            const std::filesystem::path file = (package.empty() ? data.parent_path() : package) / mesh->url;
            Model model = loadModel(file);
            // Read before the model is made ready: the web finds the colliders before its scene builder cuts it, and
            // its barriers before the fit moves what is drawn (`trackColliders`), with the pit road's ground and walls
            if (CircuitColliders colliders = circuitColliders(model, out.track); colliders.ground) {
                out.ground = std::move(colliders.ground);
                out.walls = std::move(colliders.walls);
            }
            // The drawn road laid on that ground, so the wheels sit on what is seen
            if (mesh->conformSurfaces && out.ground) {
                if (!isBaked(model, "roadFitted"))
                    fitVisualRoad(model, *out.ground, mesh->roadMaterials);
                // Strips under the road's outer edges, where the ground beside it doesn't meet them, along the lap
                std::vector<LapReach> lap;
                for (const TrackSample& sample : out.track.samples())
                    lap.push_back({sample.position.x, sample.position.z, sample.width / 2 + 15});
                if (!isBaked(model, "seamsFilled"))
                    fillRoadSeams(model, mesh->roadMaterials, lap);
            }
            findCircuitCasters(model, *mesh);
            prepareCircuitModel(model, *mesh);
            out.crowd = placeCrowd(model, out.track, out.ground.get(), crowdSeed(out.id));
            out.startLamps = StartLamps(out.track, &model);
            out.flagPanels = FlagPanels(placeFlagPosts(model, out.track, out.ground.get()));
            out.stations = stationsOf(out.track, model);
            out.scenery = std::move(model);
            out.model = file;
            return out;
        } catch (const std::exception& e) {
            std::fprintf(stderr, "%s: its model can't be read (%s); drawing it from its samples\n",
                         data.string().c_str(), e.what());
        }
    }
    out.startLamps = StartLamps(out.track, nullptr);
    out.scenery = makeTrackScenery(out.track, paintTrackPictures());
    out.stations = stationsOf(out.track, out.scenery);
    return out;
}

} // namespace lcd
