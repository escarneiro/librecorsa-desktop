// The cameras beside the track, what blocks their view, and the free camera, against the web's
// (tools/trackside-camera-reference.ts)
#include "content/sight_blockers.hpp"
#include "content/track_file.hpp"
#include "sim/free_camera.hpp"
#include "sim/trackside_cameras.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <optional>
#include <random>
#include <string>
#include <vector>

namespace {

using namespace lcd;
using Json = nlohmann::json;

const std::filesystem::path kRepository = LCD_REPOSITORY;

const Json& reference() {
    static const Json all = [] {
        std::ifstream in(kRepository / "native/tests/trackside_camera_reference.json");
        REQUIRE(in);
        return Json::parse(in);
    }();
    return all;
}

Vector3 vector(const Json& j, std::size_t from = 0) {
    return {j[from], j[from + 1], j[from + 2]};
}

/// What stands in the way there, as the tool made it
Model sceneryOf(const Json& parts) {
    Model model;
    for (const Json& part : parts) {
        MeshPart own;
        for (std::size_t i = 0; i < part["triangles"].size(); i += 3) {
            own.vertices.push_back(
                {{part["triangles"][i], part["triangles"][i + 1], part["triangles"][i + 2]}, {}, {}});
            own.indices.push_back(static_cast<std::uint32_t>(i / 3));
        }
        own.material = model.materials.size();
        own.drifting = part["drifts"];
        Material material;
        material.doubleSided = part["twoSided"];
        material.alphaMode = part["transparent"].get<bool>() ? AlphaMode::Blend : AlphaMode::Opaque;
        material.baseColor[3] = part["opacity"];
        model.materials.push_back(material);
        Node node;
        node.local = part["matrix"].get<Matrix>();
        node.mesh = model.meshes.size();
        node.hidden = part["hidden"];
        const std::size_t at = model.nodes.size();
        if (const int parent = part["parent"]; parent >= 0) {
            node.parent = static_cast<std::size_t>(parent);
            model.nodes[*node.parent].children.push_back(at);
        } else {
            model.roots.push_back(at);
        }
        model.nodes.push_back(std::move(node));
        Mesh mesh;
        mesh.parts.push_back(std::move(own));
        model.meshes.push_back(std::move(mesh));
    }
    return model;
}

/// @param within how far a place may be off (m)
void checkStations(const TracksideStations& ours, const Json& theirs, double within = 0.0) {
    REQUIRE(ours.all().size() == theirs.size());
    const auto same = [&](const Vector3& a, const Vector3& b) { return distance(a, b) <= within; };
    for (std::size_t k = 0; k < theirs.size(); k++) {
        CAPTURE(k);
        const TracksideStations::Station& station = ours.all()[k];
        CHECK(station.s == theirs[k]["s"].get<double>());
        CHECK(station.films == theirs[k]["films"].get<bool>());
        for (std::size_t j = 0; j < station.rails.points.size(); j++)
            CHECK(same(station.rails.points[j], vector(theirs[k]["points"], j * 3)));
        std::size_t i = 0;
        for (const double share : {0.0, 0.13, 0.4, 0.55, 0.999, 1.0})
            CHECK(same(station.rails.at(share), vector(theirs[k]["on"], 3 * i++)));
    }
}

} // namespace

TEST_CASE("the cameras beside the track stand and look where the web's do") {
    REQUIRE(reference().at("circuits").size() == 2);
    int blocked = 0;
    int unseen = 0;
    int moved = 0;
    int left = 0;
    int cuts = 0;
    for (const Json& circuit : reference().at("circuits")) {
        CAPTURE(circuit["name"].get<std::string>());
        const Track track(loadTrack(kRepository / circuit["file"].get<std::string>()));
        checkStations(TracksideStations(track), circuit["built"]);
        REQUIRE(circuit["scenes"].size() == 5);
        for (const Json& scene : circuit["scenes"]) {
            CAPTURE(scene["parts"].size());
            const SightLines sight(sightBlockers(sceneryOf(scene["parts"])));
            for (const Json& look : scene["looks"]) {
                const Vector3 from = vector(look["from"]);
                const Vector3 way = vector(look["dir"]);
                const double far = look["far"];
                CHECK(sight.blocked(from, way, far) == look["blocked"].get<bool>());
                const std::optional<SightLines::Hit> hit = sight.nearest(from, way, far);
                REQUIRE(hit.has_value() == !look["hit"].is_null());
                blocked += look["blocked"].get<bool>();
                if (!hit)
                    continue;
                CHECK(hit->distance == look["hit"][0].get<double>());
                CHECK(hit->normal == vector(look["hit"], 1));
                CHECK(hit->unseen == (look["hit"][4] == 1));
                unseen += hit->unseen;
            }
            TracksideStations stations(track);
            CHECK(stations.clearViews(track, sight) == scene["changed"].get<int>());
            checkStations(stations, scene["stations"]);
            moved += scene["changed"].get<int>();
            for (const TracksideStations::Station& station : stations.all())
                left += !station.films;

            TracksideCameras cameras(stations);
            for (const Json& f : scene["drive"]) {
                if (f["reset"])
                    cameras.reset();
                CarPose car;
                car.position = vector(f["position"]);
                car.velocity = vector(f["velocity"]);
                const TracksideCameras::View seen = cameras.update(f["dt"], car, f["s"], f["kerb"]);
                const Json& theirs = f["seen"];
                CHECK(seen.position == vector(theirs));
                CHECK(seen.lookAt == vector(theirs, 3));
                CHECK(seen.fieldOfViewDeg == theirs[6].get<double>());
                CHECK(seen.station == theirs[7].get<std::size_t>());
                CHECK(seen.cut == (theirs[8] == 1));
                cuts += seen.cut;
            }
        }
    }
    CHECK(blocked > 200);
    CHECK(unseen > 60);
    CHECK(moved > 80);
    CHECK(left > 5);
    CHECK(cuts > 30);
}

TEST_CASE("the free camera flies as the web's") {
    REQUIRE(reference().at("flights").size() == 12);
    for (const Json& flight : reference().at("flights")) {
        CarPose car;
        car.position = vector(flight["car"]);
        car.orientation = {flight["car"][3], flight["car"][4], flight["car"][5], flight["car"][6]};
        FreeCamera camera;
        for (const Json& step : flight["steps"]) {
            if (step["reset"]) {
                camera.reset();
                CHECK_FALSE(camera.started());
            }
            // The web puts it there before the rest, and we at the update
            if (!camera.started())
                camera.update(0.0, car, {}, std::nullopt);
            CHECK(camera.started());
            if (!step["look"].is_null())
                camera.look(step["look"][0], step["look"][1]);
            if (!step["speed"].is_null())
                camera.changeSpeed(step["speed"]);
            if (!step["wider"].is_null())
                camera.changeFieldOfView(step["wider"]);
            const Json& input = step["input"];
            const FreeCamera::Stick stick{.forwards = input["forward"],
                                          .right = input["right"],
                                          .up = input["up"],
                                          .fast = input["fast"],
                                          .slow = input["slow"],
                                          .yaw = input["lookYawRate"],
                                          .pitch = input["lookPitchRate"]};
            const FreeCamera::View seen = camera.update(
                step["dt"], car, stick,
                step["lowest"].is_null() ? std::nullopt : std::optional<double>(step["lowest"]));
            const Json& theirs = step["seen"];
            CHECK(seen.position == vector(theirs));
            CHECK(seen.turn == Quaternion{theirs[3], theirs[4], theirs[5], theirs[6]});
            CHECK(seen.fieldOfViewDeg == theirs[7].get<double>());
            CHECK(camera.speed() == theirs[8].get<double>());
            CHECK(camera.position() == seen.position);
        }
    }
}

TEST_CASE("a short lap's rails may have places twice") {
    TracksideStations::Rails rails;
    for (std::size_t i = 0; i < rails.points.size(); i++)
        rails.points[i] = {static_cast<double>(i / 2), 0.0, 0.0};
    for (const double share : {0.0, 0.1, 0.3, 0.5, 0.7, 1.0}) {
        const Vector3 at = rails.at(share);
        CHECK(std::isfinite(at.x));
        CHECK(at.x >= -0.1);
        CHECK(at.x <= 2.1);
    }
}

TEST_CASE("nothing is overlooked between a place and what stands about it") {
    std::mt19937 random(96);
    const auto within = [&](double from, double to) {
        return from + (to - from) * (static_cast<double>(random()) / 4294967295.0);
    };
    std::vector<SightTriangle> all;
    std::vector<SightLines> alone;
    for (int i = 0; i < 300; i++) {
        const Vector3 at{within(-150.0, 150.0), within(0.0, 20.0), within(-150.0, 150.0)};
        SightTriangle triangle{{}, i % 2 == 0};
        for (std::size_t c = 0; c < 9; c += 3) {
            triangle.corners[c] = static_cast<float>(at.x + within(-9.0, 9.0));
            triangle.corners[c + 1] = static_cast<float>(at.y + within(-9.0, 9.0));
            triangle.corners[c + 2] = static_cast<float>(at.z + within(-9.0, 9.0));
        }
        all.push_back(triangle);
        alone.emplace_back(std::vector{triangle});
    }
    const SightLines together(all);
    int met = 0;
    for (int i = 0; i < 2000; i++) {
        const Vector3 from{within(-190.0, 190.0), within(0.0, 20.0), within(-190.0, 190.0)};
        const Vector3 way = normalized(Vector3{within(-1.0, 1.0), within(-0.05, 0.05), within(-1.0, 1.0)});
        const double far = within(5.0, 300.0);
        std::optional<double> nearest;
        for (const SightLines& one : alone)
            if (const auto hit = one.nearest(from, way, far); hit && (!nearest || hit->distance < *nearest))
                nearest = hit->distance;
        const std::optional<SightLines::Hit> hit = together.nearest(from, way, far);
        REQUIRE(hit.has_value() == nearest.has_value());
        if (hit)
            CHECK(hit->distance == *nearest);
        met += hit.has_value();
    }
    CHECK(met > 300);
}

TEST_CASE("nothing is in the way where nothing stands") {
    const SightLines empty({});
    CHECK_FALSE(empty.blocked({}, {1.0, 0.0, 0.0}, 100.0));
    CHECK_FALSE(empty.nearest({}, {1.0, 0.0, 0.0}, 100.0));
}

/// A circuit's own model, read from its file: LCD_TRACKSIDE_REFERENCE=that.json
TEST_CASE("a local circuit's cameras stand where the web's do" *
          doctest::skip(std::getenv("LCD_TRACKSIDE_REFERENCE") == nullptr)) {
    std::ifstream in(std::getenv("LCD_TRACKSIDE_REFERENCE"));
    REQUIRE(in);
    const Json own = Json::parse(in)["own"];
    const Track track(loadTrack(own["circuit"].get<std::string>()));
    const Model model = loadModel(own["model"].get<std::string>());
    const auto began = std::chrono::steady_clock::now();
    const SightLines sight(sightBlockers(model));
    const auto filed = std::chrono::steady_clock::now();
    TracksideStations stations(track);
    CHECK(stations.clearViews(track, sight) == own["changed"].get<int>());
    const auto ms = [](auto time) { return std::chrono::duration<double, std::milli>(time).count(); };
    MESSAGE("filed in " << ms(filed - began) << " ms, looked in "
                        << ms(std::chrono::steady_clock::now() - filed) << " ms");
    checkStations(stations, own["stations"], 1e-9);
}
