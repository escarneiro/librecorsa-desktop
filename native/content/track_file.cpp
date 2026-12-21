#include "content/track_file.hpp"

#include "sim/track.hpp"

#include <nlohmann/json.hpp>

#include <array>
#include <cmath>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <utility>

namespace lcd {

namespace {

using Json = nlohmann::json;

/// Far more than any circuit needs (the Nordschleife has 20.8 km), so that a damaged length can't fill the
/// memory
constexpr double kLongestLap = 200'000.0;

double number(const Json& from, const char* name) {
    return from.at(name).get<double>();
}

std::optional<double> optionalNumber(const Json& from, const char* name) {
    const auto found = from.find(name);
    return found == from.end() ? std::nullopt : std::optional(found->get<double>());
}

Vector3 vector(const Json& from, const char* name) {
    const auto v = from.at(name).get<std::array<double, 3>>();
    return {v[0], v[1], v[2]};
}

TrackDataSample sample(const Json& from) {
    TrackDataSample out;
    out.s = number(from, "s");
    out.position = vector(from, "p");
    // Profiles of another number of columns are ignored, as the web version does
    if (const auto heights = from.find("yProf");
        heights != from.end() && heights->size() == kProfileOffsets.size())
        out.heights = heights->get<HeightProfile>();
    out.width = number(from, "w");
    out.banking = number(from, "b");
    out.grip = from.value("g", 1.0);
    out.sector = from.at("sec").get<int>();
    out.turn = from.at("turn").get<int>();
    out.zone = from.at("zone").get<std::string>();
    out.racingLine = number(from, "ro");
    out.racingLineGt3 = optionalNumber(from, "roGt3");
    out.racingLineRoad = optionalNumber(from, "roRoad");
    out.kerb = {number(from, "kL") == 1.0, number(from, "kR") == 1.0};
    out.runoff = {number(from, "rL"), number(from, "rR")};
    out.gravel = {number(from, "gL"), number(from, "gR")};
    out.wall = {number(from, "wL"), number(from, "wR")};
    if (!(out.width > 0.0))
        throw std::runtime_error("a sample's width isn't above 0");
    return out;
}

DrsZone drsZone(const Json& from) {
    return {from.at("id").get<std::string>(), number(from, "detection"), number(from, "start"),
            number(from, "end")};
}

TracksideCamera camera(const Json& from) {
    return {from.at("name").get<std::string>(),
            vector(from, "position"),
            vector(from, "forward"),
            vector(from, "up"),
            number(from, "minFov"),
            number(from, "maxFov"),
            number(from, "inPoint"),
            number(from, "outPoint")};
}

Turn turn(const Json& from) {
    return {from.at("number").get<int>(), from.at("name").get<std::string>(),
            from.value("direction", std::string()) == "left", number(from, "sApprox"),
            number(from, "apexSpeedKmh")};
}

GridSlot gridSlot(const Json& from) {
    return {from.at("slot").get<int>(), number(from, "s"),      number(from, "lateral"),
            vector(from, "position"),   number(from, "yawRad"), vector(from, "forward")};
}

template <typename Read> auto list(const Json& from, const char* name, Read read) {
    std::vector<decltype(read(from))> out;
    for (const Json& item : from.at(name))
        out.push_back(read(item));
    return out;
}

/// The usual ones with the circuit's changes. What isn't a known field with the right kind of value is
/// ignored, as the web version does.
SurfaceTable surfaceTable(const Json& about) {
    SurfaceTable out = kUsualSurfaces;
    const auto changes = about.find("surfaceTable");
    if (changes == about.end() || !changes->is_object())
        return out;
    constexpr std::array<std::pair<const char*, Surface>, kSurfaces> kinds{{
        {"road", Surface::Road},
        {"kerb", Surface::Kerb},
        {"sausage", Surface::Sausage},
        {"runoff", Surface::Runoff},
        {"pitlane", Surface::PitLane},
        {"grass", Surface::Grass},
        {"gravel", Surface::Gravel},
    }};
    constexpr std::array<std::pair<const char*, double SurfaceTraits::*>, 8> fields{{
        {"friction", &SurfaceTraits::grip},
        {"wetFriction", &SurfaceTraits::wetGrip},
        {"rollingResistance", &SurfaceTraits::drag},
        {"bumpHeightM", &SurfaceTraits::bumpHeight},
        {"bumpLengthM", &SurfaceTraits::bumpLength},
        {"bumpRise", &SurfaceTraits::bumpRise},
        {"vibration", &SurfaceTraits::rumble},
        {"maxRiseM", &SurfaceTraits::highest},
    }};
    for (const auto& [kindName, kind] : kinds) {
        const auto change = changes->find(kindName);
        if (change == changes->end() || !change->is_object())
            continue;
        for (const auto& [fieldName, field] : fields)
            if (const auto value = change->find(fieldName); value != change->end() && value->is_number())
                out[kind].*field = value->get<double>();
        if (const auto value = change->find("validTrack"); value != change->end() && value->is_boolean())
            out[kind].onTrack = value->get<bool>();
    }
    return out;
}

void check(const TrackData& track) {
    if (!(track.length >= Track::kShortestLap && track.length <= kLongestLap))
        throw std::runtime_error("the lap isn't between 250 m and 200 km long");
    if (track.samples.size() < 4)
        throw std::runtime_error("it has fewer than 4 samples");
    for (std::size_t i = 0; i < track.samples.size(); i++) {
        const double before = i == 0 ? 0.0 : track.samples[i - 1].s;
        if (track.samples[i].s < before || track.samples[i].s > track.length)
            throw std::runtime_error("its samples aren't in order along the lap");
    }
}

std::vector<std::string> strings(const Json& from, const char* key) {
    std::vector<std::string> out;
    if (const auto found = from.find(key); found != from.end())
        for (const Json& each : *found)
            out.push_back(each.get<std::string>());
    return out;
}

TrackMesh trackMesh(const Json& from) {
    TrackMesh out;
    out.url = from.value("url", std::string());
    out.roadMaterials = strings(from, "roadMaterials");
    if (const auto boxes = from.find("cutBoxes"); boxes != from.end())
        for (const Json& box : *boxes) {
            SceneryCutBox cut{};
            if (box.size() != cut.size())
                throw std::runtime_error("a scenery cut box isn't 6 numbers");
            for (std::size_t i = 0; i < cut.size(); i++)
                cut[i] = box.at(i).get<double>();
            out.cutBoxes.push_back(cut);
        }
    out.cutMaterials = strings(from, "cutMaterials");
    out.conformSurfaces = from.value("conformSurfaces", false);
    out.scenery = strings(from, "scenery");
    out.barrierMeshes = strings(from, "barrierMeshes");
    out.noShadowMeshes = strings(from, "noShadowMeshes");
    out.noShadowMaterials = strings(from, "noShadowMaterials");
    return out;
}

} // namespace

TrackData parseTrack(std::string_view json, std::string id) {
    try {
        const Json file = Json::parse(json);
        const Json& about = file.at("metadata");
        TrackData out;
        out.id = std::move(id);
        out.name = about.at("name").get<std::string>();
        out.city = about.value("city", std::string());
        out.length = number(about, "lengthMeters");
        out.baseAltitude = about.value("baseAltitudeM", 0.0);
        out.surfaces = surfaceTable(about);
        if (const auto run = about.find("pointToPoint"); run != about.end())
            out.pointToPoint =
                PointToPoint{number(*run, "finishS"), number(*run, "endS"), number(*run, "startS")};
        if (const auto mesh = about.find("mesh"); mesh != about.end() && mesh->is_object())
            out.mesh = trackMesh(*mesh);
        out.samples = list(file, "samples", sample);
        out.drsZones = list(file, "drsZones", drsZone);
        out.cameras = list(file, "cameras", camera);
        out.turns = list(file, "turns", turn);
        out.grid = list(file, "spawnGrid", gridSlot);
        check(out);
        correctDrsZones(out);
        return out;
    } catch (const std::exception& error) {
        throw std::runtime_error(std::string("Not a circuit we can read: ") + error.what());
    }
}

TrackData loadTrack(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    if (!in)
        throw std::runtime_error("Can't open " + file.string());
    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (in.bad())
        throw std::runtime_error("Can't read " + file.string());
    try {
        return parseTrack(text, file.parent_path().filename().string());
    } catch (const std::exception& error) {
        throw std::runtime_error(file.string() + ": " + error.what());
    }
}

} // namespace lcd
