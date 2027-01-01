#include "app/loaded_scene.hpp"

#include "app/track_painter.hpp"
#include "content/body_floor.hpp"
#include "content/cabin.hpp"
#include "content/car_driver.hpp"
#include "content/car_finish.hpp"
#include "content/car_rig.hpp"
#include "content/circuit_ground.hpp"
#include "content/circuit_model.hpp"
#include "content/city_streets.hpp"
#include "content/formula_car.hpp"
#include "content/mod_manifest.hpp"
#include "content/pit_road.hpp"
#include "content/seam_fill.hpp"
#include "content/shadow_casters.hpp"
#include "content/sight_blockers.hpp"
#include "content/track_file.hpp"
#include "content/track_scenery.hpp"
#include "content/visual_road.hpp"
#include "net/car_sign.hpp"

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
    const std::vector<Material> plain = out.model.materials;
    finishCar(out.model);
    dressFormula(out.model, plain);
    hideDistantDriver(out.model);
    out.mod = modCarOf(model);
    if (out.mod)
        wearLook(out.model, out.mod->look);
    keepCabinPaint(out.model);
    out.liverySlots = liverySlotsOf(out.model);
    out.skin = worn.id;
    // A model on its own is shown as it is
    out.data = carOfModel(model);
    if (out.data)
        out.seat = bodySeatOf(out.model, *out.data);
    const double middle = shapeOf(out.data.value_or(CarData{})).middle;
    out.headlamps =
        Headlamps(out.model, CarLamps(out.model, middle), out.mod ? out.mod->classId : "road", middle,
                  out.seat, out.mod && out.mod->look.lamps ? &*out.mod->look.lamps : nullptr);
    if (out.mod && out.mod->look.lamps)
        out.headlamps.lightParts(out.model, out.mod->look.lamps->islands);
    for (const std::size_t cover : out.headlamps.covers())
        out.model.materials[cover].baseColor[3] = kClearCover;
    out.extras = CarExtras(out.model);
    out.dents = CarDents(out.model);
    // These last, as they add to the model
    out.wheels = CarWheels(out.model);
    out.dash = CarDash(out.model, out.data.value_or(CarData{}).revLights,
                       out.mod && out.mod->look.wheelPage ? &*out.mod->look.wheelPage : nullptr);
    out.standIn = StandInDriver::in(out.model);
    dressDriver(out.model, out.liverySlots);
    out.paint = readLivery(out.liverySlots, worn.livery);
    out.notes = out.paint.notes;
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
            kind.own = std::make_shared<const LoadedCar>(loadCar(listed->model, listed->id));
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

/// The listed car that somebody drives, and which of its liveries it wears. In place of one that isn't here
/// another on the same physics; none for the player's own
struct Chosen {
    const ContentCar* car = nullptr;
    std::size_t skin = 0;
    bool theirs = false;
};
Chosen chosenFor(const net::SharedRoad::Look& look, const GameContent& game, const LoadedCar& player) {
    const auto drives = [](const ContentCar& car) { return !car.notDrivable; };
    if (const std::optional<net::CarSign> sign = net::signIn(look.livery))
        for (const ContentCar& car : game.cars)
            if (drives(car) && net::signOf(car.id) == sign->car)
                return {&car, sign->skin, true};
    if (player.data && player.data->model == look.vehicle)
        return {game.car(player.id), 0, false};
    for (const ContentCar& car : game.cars)
        if (drives(car) && car.physics == look.vehicle)
            return {&car, 0, false};
    return {game.car(player.id), 0, false};
}

} // namespace

LoadedOnline loadOnline(const std::vector<net::SharedRoad::Look>& looks, const GameContent& game,
                        const LoadedCar& player,
                        const std::vector<std::shared_ptr<const LoadedCar>>& before) {
    LoadedOnline out;
    std::vector<std::string> ids;
    std::vector<std::vector<std::size_t>> skins;
    for (const net::SharedRoad::Look& look : looks) {
        const Chosen chosen = chosenFor(look, game, player);
        const std::string id = chosen.car != nullptr ? chosen.car->id : player.id;
        const auto at = static_cast<std::size_t>(std::ranges::find(ids, id) - ids.begin());
        if (at == ids.size()) {
            ids.push_back(id);
            skins.emplace_back();
            LoadedFieldCar& kind = out.field.emplace_back();
            if (id != player.id) {
                const auto there =
                    std::ranges::find_if(before, [&](const auto& car) { return car && car->id == id; });
                kind.own = there != before.end()
                               ? *there
                               : std::make_shared<const LoadedCar>(loadCar(chosen.car->model, id));
            }
            kind.levels = carLevels((kind.own ? *kind.own : player).model);
        }
        LoadedFieldCar& kind = out.field[at];
        const bool painted = chosen.car != nullptr && chosen.skin < chosen.car->skins.size();
        // The one it comes with, where there is no such livery
        const std::size_t skin = painted ? chosen.skin : 0;
        auto paint = static_cast<std::size_t>(std::ranges::find(skins[at], skin) - skins[at].begin());
        if (paint == skins[at].size()) {
            skins[at].push_back(skin);
            kind.paints.push_back(
                readLivery((kind.own ? *kind.own : player).liverySlots,
                           painted ? liveryOf(*chosen.car, chosen.car->skins[skin]) : std::nullopt));
        }
        out.worn.emplace_back(at, paint);
        out.theirs.push_back(chosen.theirs);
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

namespace {

/// Those of its package that can be read: without one the circuit stays as it is
std::vector<Scenery> sceneriesOf(const TrackMesh& mesh, const std::filesystem::path& package) {
    std::vector<Scenery> out;
    for (const std::string& name : mesh.scenery) {
        try {
            if (!isSafeModPath(name))
                throw std::runtime_error("that isn't a path in the package");
            out.push_back(loadScenery(package / name));
        } catch (const std::exception& e) {
            std::fprintf(stderr, "%s: this scenery is left out (%s)\n", name.c_str(), e.what());
        }
    }
    return out;
}

} // namespace

LoadedTrack loadTrackScene(const std::filesystem::path& data, std::string id, const std::filesystem::path& package) {
    LoadedTrack out{data, std::move(id), Track(loadTrack(data)), {}, {}, {}, {}, {}, {}, {}};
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
            out.beside = sceneriesOf(*mesh, package.empty() ? data.parent_path() : package);
            for (const Scenery& scenery : out.beside)
                hideReplaced(model, scenery);
            if (std::ranges::any_of(out.beside, &Scenery::city)) {
                layCityRoad(model);
                closeStreets(model, out.track.data().closedStreets);
            }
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
