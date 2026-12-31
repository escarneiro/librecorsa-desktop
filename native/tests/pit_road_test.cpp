#include "content/circuit_ground.hpp"
#include "content/circuit_walls.hpp"
#include "content/model.hpp"
#include "content/pit_road.hpp"
#include "content/track_file.hpp"
#include "sim/pit_lane.hpp"
#include "sim/surface.hpp"
#include "sim/track.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <bit>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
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
        const char* own = std::getenv("LCD_PIT_ROAD_REFERENCE");
        std::ifstream in(own ? std::filesystem::path(own) : kRepository / "native/tests/pit_road_reference.json");
        REQUIRE(in.is_open());
        return Json::parse(in);
    }();
    return made;
}

std::string text(const std::filesystem::path& file) {
    std::ifstream in(file);
    return {std::istreambuf_iterator<char>(in), {}};
}

/// The circuit as the tool made it: the Test Pad with its pit lane, model settings and box count
lcd::TrackData circuitOf(const Json& entry) {
    if (entry.contains("circuitFile"))
        return lcd::parseTrack(text(entry["circuitFile"].get<std::string>()), "own");
    Json raw = Json::parse(text(kRepository / "test-content/tracks/test_pad/track_data.json"));
    raw["pitLane"] = entry["pitLane"];
    raw["metadata"]["mesh"] = entry["mesh"];
    if (entry.contains("pitboxes"))
        raw["metadata"]["pitboxes"] = entry["pitboxes"];
    return lcd::parseTrack(raw.dump(), "pad");
}

std::string hashOf(const std::vector<lcd::Vector3>& corners) {
    std::uint32_t h = 0x811c9dc5;
    for (const lcd::Vector3& v : corners)
        for (const double c : {v.x, v.y, v.z}) {
            h ^= std::bit_cast<std::uint32_t>(static_cast<float>(c));
            h *= 0x01000193u;
        }
    char out[16];
    std::snprintf(out, sizeof out, "%x", h);
    return out;
}

struct Added {
    std::string name;
    const std::vector<lcd::Vector3>* corners;
};

void sameMesh(const Added& ours, const Json& theirs) {
    INFO(ours.name);
    CHECK(ours.name == theirs["name"].get<std::string>());
    CHECK(ours.corners->size() / 3 == theirs["count"].get<std::size_t>());
    CHECK(hashOf(*ours.corners) == theirs["hash"].get<std::string>());
    if (theirs.contains("positions")) {
        const Json& p = theirs["positions"];
        std::size_t shown = 0;
        for (std::size_t i = 0; i < ours.corners->size() && i * 3 < p.size(); i++) {
            const lcd::Vector3& v = (*ours.corners)[i];
            const std::array<double, 3> mine{v.x, v.y, v.z};
            for (std::size_t c = 0; c < 3; c++)
                if (static_cast<float>(mine[c]) != p[i * 3 + c].get<float>() && shown++ < 5)
                    MESSAGE("corner " << i << "." << c << ": " << mine[c] << " against " << p[i * 3 + c].get<double>());
        }
    }
}

std::uint64_t bits(double v) {
    return std::bit_cast<std::uint64_t>(v);
}

} // namespace

TEST_CASE("the pit road, its ground and walls are built as the web builds them") {
    struct {
        std::size_t unseen = 0, edges = 0, bridge = 0, onBridge = 0;
    } reached;
    for (const Json& entry : reference().at("circuits")) {
        const std::string file = entry.value("file", std::string());
        INFO("circuit " << file);
        const lcd::TrackData data = circuitOf(entry);
        const lcd::Track track(data);
        const lcd::Model model = lcd::loadModel(entry.contains("circuitFile") ? std::filesystem::path(file) : kRepository / file);
        const bool conform = data.mesh && data.mesh->conformSurfaces;

        // As circuitColliders takes the steps, to see what is added on the way
        const std::optional<std::vector<lcd::GroundLayer>> layers = lcd::modelGroundLayers(model, conform, data.mesh && data.mesh->scanRunoff,
                                                 data.mesh && data.mesh->ownGround);
        REQUIRE(layers);
        lcd::MeshGround ground(*layers, data.surfaces, conform);
        REQUIRE(data.pitLane);
        const std::optional<lcd::PitLane> lane = lcd::PitLane::build(*data.pitLane, track, data.pitBoxes);
        REQUIRE(lane);
        const std::optional<lcd::WallFilter> laneFilter = lcd::pitLaneWallFilter(*lane);
        const lcd::Walls own(lcd::wallTriangles(model, data.mesh.value_or(lcd::TrackMesh{})),
                             [&](double x, double z, double nx, double nz) { return lcd::facesRoad(track, x, z, nx, nz); },
                             laneFilter ? *laneFilter : lcd::WallFilter());
        const lcd::PitRoad road = lcd::pitRoadOf(model, track, *lane, ground, own);
        std::vector<Added> added;
        if (!road.edges.empty())
            added.push_back({"Track_Collider_Wall_PitEdge", &road.edges});
        if (road.bridge)
            added.push_back({road.bridge->name, &road.bridge->corners});
        for (const lcd::GroundLayer& layer : road.road)
            added.push_back({layer.name, &layer.corners});
        reached.unseen += road.unseen.size();
        reached.edges += road.edges.size();
        reached.bridge += road.bridge ? 1 : 0;
        const Json& theirs = entry.at("added");
        REQUIRE(added.size() == theirs.size());
        for (std::size_t i = 0; i < added.size(); i++)
            sameMesh(added[i], theirs[i]);

        // What it ends with: the walls, and the ground around the lane
        const lcd::CircuitColliders colliders = lcd::circuitColliders(model, track);
        REQUIRE(colliders.ground);
        const Json& segments = entry.at("segments");
        REQUIRE(colliders.walls->faces().size() * 6 == segments.size());
        for (std::size_t i = 0; i < colliders.walls->faces().size(); i++) {
            const lcd::WallFace& f = colliders.walls->faces()[i];
            const std::array<float, 6> ours{f.ax, f.az, f.bx, f.bz, f.low, f.high};
            INFO("wall face " << i);
            for (std::size_t k = 0; k < ours.size(); k++)
                CHECK(std::bit_cast<std::uint32_t>(ours[k]) ==
                      std::bit_cast<std::uint32_t>(static_cast<float>(segments[i * 6 + k].get<double>())));
        }
        std::size_t found = 0;
        for (const Json& a : entry.at("answers")) {
            const double x = a[0].get<double>();
            const double z = a[1].get<double>();
            const double probe = a[2].get<double>();
            lcd::GroundHit hit;
            const bool there = colliders.ground->at({x, z}, probe, hit);
            INFO("ground at " << x << ", " << z << " from " << probe);
            REQUIRE(there == (a.size() > 3));
            if (!there)
                continue;
            found++;
            if (a[5] == "Track_Surface_Pitlane_Bridge")
                reached.onBridge++;
            CHECK(bits(hit.height) == bits(a[3].get<double>()));
            CHECK(lcd::kSurfaceNames[static_cast<std::size_t>(hit.surface)] == a[4].get<std::string>());
            CHECK(colliders.ground->layerName(hit.layer) == a[5].get<std::string>());
            CHECK(bits(hit.normal.x) == bits(a[6].get<double>()));
            CHECK(bits(hit.normal.y) == bits(a[7].get<double>()));
            CHECK(bits(hit.normal.z) == bits(a[8].get<double>()));
            CHECK(bits(hit.grip) == bits(a[9].get<double>()));
        }
        CHECK(found > 0);
    }
    // The made-up circuits reach every part
    if (!std::getenv("LCD_PIT_ROAD_REFERENCE")) {
        CHECK(reached.unseen > 0);
        CHECK(reached.edges > 0);
        CHECK(reached.bridge > 0);
        CHECK(reached.onBridge > 0);
    }
}
