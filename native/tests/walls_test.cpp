#include "content/circuit_walls.hpp"
#include "content/model.hpp"
#include "content/track_file.hpp"
#include "sim/pit_lane.hpp"
#include "sim/track.hpp"
#include "sim/walls.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <array>
#include <bit>
#include <cstdlib>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

namespace {

using Json = nlohmann::json;

const std::filesystem::path kRepository = LCD_REPOSITORY;

const Json& reference() {
    static const Json made = [] {
        // A circuit of one's own, as the tool's CIRCUIT= MODEL= mode wrote it
        const char* own = std::getenv("LCD_WALLS_REFERENCE");
        std::ifstream in(own ? std::filesystem::path(own) : kRepository / "native/tests/walls_reference.json");
        REQUIRE(in.is_open());
        return Json::parse(in);
    }();
    return made;
}

/// The circuit as the tool made it: its pit lane, box count and hill climb given, and its model's description
lcd::TrackData circuitOf(const Json& entry, const Json& mesh = nullptr) {
    if (entry.contains("circuitFile")) {
        std::ifstream in(entry["circuitFile"].get<std::string>());
        return lcd::parseTrack(std::string(std::istreambuf_iterator<char>(in), {}), "own");
    }
    const std::string name = entry.value("circuit", std::string("pad"));
    const std::filesystem::path file = name == "pad" ? kRepository / "test-content/tracks/test_pad/track_data.json"
                                                     : kRepository / "native/tests/hilly_track.json";
    std::ifstream in(file);
    Json raw = Json::parse(in);
    raw["pitLane"] = entry.contains("pitLane") ? entry["pitLane"] : Json(nullptr);
    if (entry.contains("pitboxes"))
        raw["metadata"]["pitboxes"] = entry["pitboxes"];
    else
        raw["metadata"].erase("pitboxes");
    if (entry.value("climb", false)) {
        const double length = raw["metadata"]["lengthMeters"].get<double>();
        raw["metadata"]["pointToPoint"] = {{"finishS", length * 0.8}, {"endS", length * 0.9}, {"startS", length * 0.95}};
    }
    if (!mesh.is_null())
        raw["metadata"]["mesh"] = mesh;
    return lcd::parseTrack(raw.dump(), name);
}

std::uint64_t bits(double v) {
    return std::bit_cast<std::uint64_t>(v);
}

void sameList(const std::vector<double>& ours, const Json& theirs, const char* what) {
    REQUIRE(ours.size() == theirs.size());
    for (std::size_t i = 0; i < ours.size(); i++) {
        INFO(what << " " << i);
        CHECK(bits(ours[i]) == bits(theirs[i].get<double>()));
    }
}

} // namespace

TEST_CASE("pit lanes are placed against the lap as the web places them") {
    std::size_t built = 0;
    for (const Json& entry : reference().at("lanes")) {
        INFO("pit lane " << entry["pitLane"].dump().substr(0, 300));
        const lcd::TrackData data = circuitOf(entry);
        const lcd::Track track(data);
        const std::optional<lcd::PitLane> lane =
            data.pitLane ? lcd::PitLane::build(*data.pitLane, track, data.pitBoxes) : std::nullopt;
        const Json& theirs = entry.at("lane");
        REQUIRE(lane.has_value() == !theirs.is_null());
        if (!lane)
            continue;
        built++;
        sameList(lane->px, theirs["px"], "px");
        sameList(lane->py, theirs["py"], "py");
        sameList(lane->pz, theirs["pz"], "pz");
        sameList(lane->cum, theirs["cum"], "cum");
        for (const auto& [ours, key] :
             {std::pair{lane->length, "length"}, std::pair{lane->leaveM, "leaveM"}, std::pair{lane->rejoinM, "rejoinM"},
              std::pair{lane->limitStartM, "limitStartM"}, std::pair{lane->limitEndM, "limitEndM"},
              std::pair{lane->limitKmh, "limitKmh"}, std::pair{lane->corridor, "corridor"},
              std::pair{lane->stayCorridor, "stayCorridor"}, std::pair{lane->leaveTrackS, "leaveTrackS"},
              std::pair{lane->rejoinTrackS, "rejoinTrackS"}}) {
            INFO(key);
            CHECK(bits(ours) == bits(theirs.at(key).get<double>()));
        }
        CHECK(lane->side == theirs["side"].get<int>());
        CHECK(lane->entrySide == theirs["entrySide"].get<int>());
        CHECK(lane->realBoxes == theirs["realBoxes"].get<bool>());
        REQUIRE(lane->boxes.size() == theirs["boxes"].size());
        for (std::size_t b = 0; b < lane->boxes.size(); b++) {
            const lcd::PitBox& box = lane->boxes[b];
            const Json& their = theirs["boxes"][b];
            INFO("box " << b);
            CHECK(box.index == their[0].get<std::size_t>());
            const std::array<double, 6> ours{box.x, box.y, box.z, box.yaw, box.laneM, box.offset};
            for (std::size_t k = 0; k < ours.size(); k++)
                CHECK(bits(ours[k]) == bits(their[k + 1].get<double>()));
        }
        for (std::size_t i = 0; i < theirs["along"].size(); i++) {
            const double m = theirs["along"][i].get<double>();
            INFO("at " << m << " m along");
            CHECK(bits(lane->trackSAt(m)) == bits(theirs["trackS"][i].get<double>()));
            const lcd::PitLanePoint p = lane->pointAt(m);
            const std::array<double, 5> ours{p.x, p.y, p.z, p.tx, p.tz};
            for (std::size_t k = 0; k < ours.size(); k++)
                CHECK(bits(ours[k]) == bits(theirs["points"][i][k].get<double>()));
        }
        const std::optional<lcd::WallFilter> filter = lcd::pitLaneWallFilter(*lane);
        REQUIRE(filter.has_value() == !theirs["leftOut"].is_null());
        if (!filter)
            continue;
        std::string leftOut;
        for (const Json& s : theirs["segments"])
            leftOut += (*filter)(s[0].get<double>(), s[1].get<double>(), s[2].get<double>(), s[3].get<double>()) ? '1' : '0';
        CHECK(leftOut == theirs["leftOut"].get<std::string>());
    }
    if (!std::getenv("LCD_WALLS_REFERENCE"))
        CHECK(built > 100);
}

TEST_CASE("a circuit model's walls are read as the web reads them") {
    for (const Json& entry : reference().at("models")) {
        const bool pad = entry.value("padModel", false);
        INFO((pad ? "the pad's model" : "the wall models") << ", barriers " << entry["barriers"].dump()
                                                         << (entry.contains("pitLane") ? ", a pit lane" : ""));
        lcd::TrackData data = circuitOf(pad ? Json{{"pitLane", nullptr}} : entry);
        const bool own = entry.contains("file");
        if (!own) {
            Json mesh = {{"barrierMeshes", entry.at("barriers")}};
            if (entry.contains("areas"))
                mesh["barrierAreas"] = entry["areas"];
            data = circuitOf(pad ? Json{{"pitLane", nullptr}} : entry, mesh);
        }
        const lcd::Track track(data);
        const lcd::Model model =
            lcd::loadModel(own ? std::filesystem::path(entry["file"].get<std::string>())
                               : kRepository / (pad ? "native/tests/pad_model.glb" : "native/tests/wall_models.glb"));
        const lcd::Walls walls = lcd::circuitWalls(model, track);
        const Json& segments = entry.at("segments");
        REQUIRE(walls.faces().size() * 6 == segments.size());
        for (std::size_t i = 0; i < walls.faces().size(); i++) {
            const lcd::WallFace& f = walls.faces()[i];
            INFO("face " << i);
            const std::array<float, 6> ours{f.ax, f.az, f.bx, f.bz, f.low, f.high};
            for (std::size_t k = 0; k < ours.size(); k++)
                CHECK(std::bit_cast<std::uint32_t>(ours[k]) ==
                      std::bit_cast<std::uint32_t>(static_cast<float>(segments[i * 6 + k].get<double>())));
        }
        std::array<const lcd::WallFace*, 64> found{};
        for (const Json& q : entry.at("near")) {
            const std::size_t count = walls.near({q[0].get<double>(), q[1].get<double>()}, q[2].get<double>(), found);
            std::vector<std::size_t> ids;
            for (std::size_t i = 0; i < count; i++)
                ids.push_back(static_cast<std::size_t>(found[i] - walls.faces().data()));
            INFO("near " << q[0] << ", " << q[1] << " within " << q[2]);
            CHECK(ids == q[3].get<std::vector<std::size_t>>());
        }
    }
}
