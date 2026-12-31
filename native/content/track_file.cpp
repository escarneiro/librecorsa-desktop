#include "content/track_file.hpp"

#include "sim/track.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <charconv>
#include <cctype>
#include <cmath>
#include <limits>
#include <string_view>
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
    // as the web reads them (`mesh?.scanRunoff === true`): anything but true is no
    const auto isTrue = [&from](const char* key) {
        const auto found = from.find(key);
        return found != from.end() && found->is_boolean() && found->get<bool>();
    };
    out.scanRunoff = isTrue("scanRunoff");
    out.ownGround = isTrue("ownGround");
    out.scenery = strings(from, "scenery");
    out.barrierMeshes = strings(from, "barrierMeshes");
    if (const auto areas = from.find("barrierAreas"); areas != from.end())
        for (const Json& area : *areas) {
            DrawnBarrierArea& made = out.barrierAreas.emplace_back();
            made.meshes = strings(area, "meshes");
            for (const Json& point : area.at("within"))
                made.within.push_back({point.at(0).get<double>(), point.at(1).get<double>()});
        }
    out.noShadowMeshes = strings(from, "noShadowMeshes");
    out.noShadowMaterials = strings(from, "noShadowMaterials");
    return out;
}

/// The value, when it is a number
std::optional<double> numberIn(const Json& from, const char* key) {
    const auto found = from.find(key);
    return found != from.end() && found->is_number() ? std::optional(found->get<double>()) : std::nullopt;
}

/// Of `list`, the arrays at least `least` long and all numbers (`Array.isArray(p) && p.length >= least &&
/// p.every(Number.isFinite)`)
std::vector<std::vector<double>> numberRows(const Json& list, std::size_t least) {
    std::vector<std::vector<double>> out;
    if (!list.is_array())
        return out;
    for (const Json& row : list) {
        if (!row.is_array() || row.size() < least ||
            !std::ranges::all_of(row, [](const Json& v) { return v.is_number(); }))
            continue;
        std::vector<double>& kept = out.emplace_back();
        for (const Json& v : row)
            kept.push_back(v.get<double>());
    }
    return out;
}

/// A value as JavaScript's `ToNumber` (`Math.round(value)`) reads it; none for null, which `??` passes over.
/// Strings in decimal, `Infinity` or 0x, 0o and 0b whole numbers, with white space round them
std::optional<double> jsNumber(const Json& value) {
    constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
    if (value.is_null())
        return std::nullopt;
    if (value.is_number())
        return value.get<double>();
    if (value.is_boolean())
        return value.get<bool>() ? 1.0 : 0.0;
    // An array reads as its elements joined by commas: none is "", one as its own text
    if (value.is_array() && value.empty())
        return 0.0;
    if (value.is_array() && value.size() == 1 && (value[0].is_null() || value[0].is_number() || value[0].is_string() || value[0].is_array()))
        return value[0].is_null() ? 0.0 : jsNumber(value[0]).value_or(0.0);
    if (!value.is_string())
        return kNaN;
    std::string text = value.get<std::string>();
    const auto space = [](char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\v' || c == '\f'; };
    while (!text.empty() && space(text.back()))
        text.pop_back();
    std::size_t from = 0;
    while (from < text.size() && space(text[from]))
        from++;
    text.erase(0, from);
    if (text.empty())
        return 0.0;
    for (const auto& [name, sign] : {std::pair{"Infinity", 1.0}, std::pair{"+Infinity", 1.0}, std::pair{"-Infinity", -1.0}})
        if (text == name)
            return sign * std::numeric_limits<double>::infinity();
    if (text.size() > 2 && text[0] == '0' && std::string_view("xXoObB").find(text[1]) != std::string_view::npos) {
        const int radix = text[1] == 'x' || text[1] == 'X' ? 16 : text[1] == 'o' || text[1] == 'O' ? 8 : 2;
        double out = 0.0;
        for (std::size_t i = 2; i < text.size(); i++) {
            const char c = static_cast<char>(std::tolower(static_cast<unsigned char>(text[i])));
            const int digit = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : 99;
            if (digit >= radix)
                return kNaN;
            out = out * radix + digit;
        }
        return out;
    }
    // A decimal literal and nothing else
    const bool plus = text[0] == '+';
    const std::string_view number = std::string_view(text).substr(plus ? 1 : 0);
    if (number.empty() || number.find_first_not_of("0123456789.eE+-") != std::string_view::npos)
        return kNaN;
    double out = 0.0;
    const auto [end, error] = std::from_chars(number.data(), number.data() + number.size(), out);
    if (end != number.data() + number.size() || (error != std::errc() && error != std::errc::result_out_of_range))
        return kNaN;
    return out;
}

/// What the web's `PitLaneModel.build` reads of a circuit's `pitLane`
PitLaneData pitLane(const Json& from) {
    PitLaneData out;
    if (const auto none = from.find("none"); none != from.end())
        out.none = none->is_boolean()  ? none->get<bool>()
                   : none->is_number() ? none->get<double>() != 0.0
                   : none->is_string() ? !none->get<std::string>().empty()
                                       : !none->is_null();
    out.entryS = numberIn(from, "entryS");
    out.version = numberIn(from, "v");
    out.leaveM = numberIn(from, "leaveM");
    out.rejoinM = numberIn(from, "rejoinM");
    out.limitStartM = numberIn(from, "limitStartM");
    out.limitEndM = numberIn(from, "limitEndM");
    out.limitKmh = numberIn(from, "limitKmh");
    if (const auto line = from.find("centerline"); line != from.end())
        out.centreline = numberRows(*line, 3);
    if (const auto boxes = from.find("boxes"); boxes != from.end() && boxes->is_array()) {
        out.listsBoxes = !boxes->empty();
        out.boxes = numberRows(*boxes, 4);
    }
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
        if (const auto lane = file.find("pitLane"); lane != file.end() && lane->is_object())
            out.pitLane = pitLane(*lane);
        if (const auto streets = file.find("streets"); streets != file.end() && streets->is_object())
            if (const auto closed = streets->find("closed"); closed != streets->end())
                for (const std::vector<double>& c : numberRows(*closed, 6))
                    out.closedStreets.push_back({{c[0], c[1], c[2]}, c[3], c[4], c[5]});
        if (const auto boxes = about.find("pitboxes"); boxes != about.end())
            out.pitBoxes = jsNumber(*boxes);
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
