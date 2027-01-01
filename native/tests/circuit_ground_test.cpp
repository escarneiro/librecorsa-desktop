// The ground read from a circuit's model, against the web's TrackColliderQuery.fromTrackRoot on the same made-up models
// (tools/ground-model-reference.ts), and the Three.js object tree it reads them from
#include "content/circuit_ground.hpp"
#include "content/three_tree.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace lcd;
using Json = nlohmann::json;

const std::filesystem::path kRepository = LCD_REPOSITORY;

const Json& reference() {
    static const Json all = [] {
        // Or a circuit's own model, checked locally (the tool's MODEL)
        const char* other = std::getenv("LCD_GROUND_REFERENCE");
        std::ifstream in(other ? std::filesystem::path(other) : kRepository / "native/tests/circuit_ground_reference.json");
        REQUIRE(in);
        return Json::parse(in);
    }();
    return all;
}

std::vector<std::byte> decoded(const std::string& base64) {
    static constexpr std::string_view kDigits = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::vector<std::byte> out;
    unsigned buffer = 0;
    int bits = 0;
    for (const char c : base64) {
        if (c == '=')
            break;
        buffer = buffer << 6 | static_cast<unsigned>(kDigits.find(c));
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            out.push_back(static_cast<std::byte>((buffer >> bits) & 0xFF));
        }
    }
    return out;
}

/// FNV-1a over the corners' bytes, as float32: as the tool hashes them
std::uint32_t hashOf(const std::vector<Vector3>& corners) {
    std::uint32_t h = 0x811c9dc5U;
    for (const Vector3& c : corners)
        for (const double v : {c.x, c.y, c.z}) {
            const auto bits = std::bit_cast<std::uint32_t>(static_cast<float>(v));
            for (int b = 0; b < 32; b += 8) {
                h ^= (bits >> b) & 0xFFU;
                h *= 0x01000193U;
            }
        }
    return h;
}

/// A number of the reference: JSON writes infinities as null
double numberOf(const Json& value) {
    return value.is_null() ? std::numeric_limits<double>::infinity() : value.get<double>();
}

/// The hit as the tool lists it
Json listed(bool found, const GroundHit& hit, const MeshGround& ground) {
    if (!found)
        return Json::array({0});
    const SurfaceTraits& t = hit.traits;
    return Json::array({1, hit.height, hit.normal.x, hit.normal.y, hit.normal.z, static_cast<int>(hit.surface), hit.grip,
                        t.grip, t.wetGrip, t.drag, t.bumpHeight, t.bumpLength, t.bumpRise, t.rumble,
                        t.onTrack ? 1 : 0, t.highest, ground.layerName(hit.layer)});
}

/// Whether two listed hits are the same to the bit (infinity as null)
bool same(const Json& expected, const Json& actual) {
    if (expected.size() != actual.size())
        return false;
    for (std::size_t i = 0; i < expected.size(); i++) {
        if (expected[i].is_string() || actual[i].is_string()) {
            if (expected[i] != actual[i])
                return false;
            continue;
        }
        const double e = numberOf(expected[i]);
        const double a = numberOf(actual[i]);
        if (std::bit_cast<std::uint64_t>(e) != std::bit_cast<std::uint64_t>(a) && !(e == 0.0 && a == 0.0 && i == 0))
            return false;
    }
    return true;
}

} // namespace

TEST_CASE("a circuit model's ground is the web's") {
    std::size_t grounds = 0;
    std::size_t asked = 0;
    for (std::size_t c = 0; c < reference()["cases"].size(); c++) {
        const Json& expected = reference()["cases"][c];
        CAPTURE(c);
        const Model model = expected.contains("file") ? loadModel(expected.at("file").get<std::string>())
                                                      : parseModel(decoded(expected.at("glb").get<std::string>()));
        const bool fitted = expected.at("fitted").get<bool>();
        const std::optional<std::vector<GroundLayer>> layers = modelGroundLayers(model, fitted, expected.value("scanRunoff", false));
        REQUIRE(layers.has_value() == !expected.at("ground").is_null());
        if (!layers)
            continue;
        grounds++;
        const Json& web = expected.at("ground");
        REQUIRE(layers->size() == web.at("layers").size());
        for (std::size_t l = 0; l < layers->size(); l++) {
            const GroundLayer& layer = (*layers)[l];
            const Json& w = web.at("layers")[l];
            CAPTURE(l);
            CHECK(layer.name == w.at("name").get<std::string>());
            CHECK(layer.coarseRoad == w.at("road").get<bool>());
            if (w.at("surface").is_null())
                CHECK_FALSE(layer.surface.has_value());
            else
                CHECK(layer.surface == surfaceNamed(w.at("surface").get<std::string>()));
            CHECK(layer.corners.size() == 3 * w.at("triangles").get<std::size_t>());
            CHECK(hashOf(layer.corners) == w.at("corners").get<std::uint32_t>());
        }

        MeshGround ground(*layers, kUsualSurfaces, fitted);
        for (const Json& q : web.at("hits")) {
            GroundHit hit;
            const Json& at = q.at("at");
            const bool found = ground.at({at[0].get<double>(), at[1].get<double>()}, at[2].get<double>(), hit);
            const Json mine = listed(found, hit, ground);
            CAPTURE(at.dump());
            CAPTURE(mine.dump());
            CHECK_MESSAGE(same(q.at("hit"), mine), q.at("hit").dump());
            asked++;
        }
        for (const Json& q : web.at("many")) {
            std::vector<GroundPoint> places;
            for (std::size_t k = 0; k < q.at("xs").size(); k++)
                places.push_back({q.at("xs")[k].get<double>(), q.at("zs")[k].get<double>()});
            std::vector<GroundHit> hits(8);
            const unsigned found = ground.atEach(places, q.at("probe").get<double>(), std::span(hits).first(places.size()),
                                                 q.at("full").get<std::size_t>());
            Json mine = Json::array({found});
            for (std::size_t k = 0; k < places.size(); k++)
                if ((found >> k) & 1U) {
                    if (k < q.at("full").get<std::size_t>())
                        mine.push_back(listed(true, hits[k], ground));
                    else
                        mine.push_back(hits[k].height);
                }
            const Json& answers = q.at("answers");
            bool alike = answers.size() == mine.size() && answers[0] == mine[0];
            for (std::size_t k = 1; alike && k < answers.size(); k++)
                alike = answers[k].is_array() ? same(answers[k], mine[k]) : same(Json::array({answers[k]}), Json::array({mine[k]}));
            CHECK_MESSAGE(alike, answers.dump() << "\n" << mine.dump());
            asked++;
        }
        for (const Json& q : web.at("base")) {
            GroundHit hit;
            const Json& at = q.at("at");
            const bool found = ground.withoutKerbs({at[0].get<double>(), at[1].get<double>()}, at[2].get<double>(), hit);
            CHECK_MESSAGE(same(q.at("hit"), listed(found, hit, ground)), q.at("hit").dump());
            asked++;
        }
    }
    MESSAGE(grounds << " models with ground, " << asked << " questions");
    if (!std::getenv("LCD_GROUND_REFERENCE"))
        CHECK(grounds > 50);
}

TEST_CASE("Three.js names a model's objects as its loader does") {
    Model model;
    model.meshes = {{.name = "Road", .extras = R"({"surface":"road","grip":0.9})", .parts = {MeshPart{}}},
                    {.name = "", .extras = R"({"surface":"kerb"})", .parts = {MeshPart{}, MeshPart{}}}};
    const auto node = [](std::string name, std::optional<std::size_t> mesh, std::string extras = {}) {
        Node n;
        n.name = std::move(name);
        n.mesh = mesh;
        n.extras = std::move(extras);
        n.local = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
        return n;
    };
    model.nodes = {node("Track Collider Road", 0, R"({"grip":1})"), node("Road", std::nullopt), node("", 0),
                   node("", 1), node("Road", 1)};
    model.nodes[1].children = {2};
    model.nodes[2].parent = 1;
    model.scenes = {{.name = "Road", .extras = R"({"surface":"grass"})", .nodes = {0, 1, 3, 4}}};
    model.shownScene = 0;
    model.roots = model.scenes[0].nodes;

    const ThreeTree tree = threeTree(model, "CircuitTrack");
    std::vector<std::string> names;
    tree.traverse([&](std::size_t at) { names.push_back(tree.objects[at].name); });
    // The scene's name first, then the nodes', then each mesh part's; a shared mesh's copies are numbered
    const std::vector<std::string> expected{"CircuitTrack", "Track_Collider_Road", "Road_1", "Road_3_instance_1",
                                            "_instance_0", "mesh_1", "mesh_1_1", "Road_2", "mesh_1", "mesh_1_1"};
    CHECK(names == expected);
    CHECK(tree.objects[0].userData == Json::parse(R"({"surface":"grass"})"));
    CHECK(tree.objects[1].userData == Json::parse(R"({"surface":"road","grip":1})"));
}

namespace {

/// The layer of that name, or none
const lcd::GroundLayer* layerNamed(const std::vector<lcd::GroundLayer>& layers, std::string_view name) {
    for (const lcd::GroundLayer& layer : layers)
        if (layer.name == name)
            return &layer;
    return nullptr;
}

bool sameCorners(const lcd::GroundLayer& a, const lcd::GroundLayer& b) {
    if (a.corners.size() != b.corners.size())
        return false;
    for (std::size_t i = 0; i < a.corners.size(); i++)
        if (a.corners[i].x != b.corners[i].x || a.corners[i].y != b.corners[i].y || a.corners[i].z != b.corners[i].z)
            return false;
    return true;
}

} // namespace

// `scanRunoff` (`metadata.mesh.scanRunoff`, upstream's conformTrackSurfaceColliders since 0c90ccf25): the bands lie
// on the mod's own heights, and the fitting moves only the road collider. On the made-up Test Pad's model the fit
// moves the run-off, gravel and grass; with scanRunoff they stay as modelled (cut off the road as before), while the
// road collider is fitted just the same
TEST_CASE("scanRunoff leaves the bands as modelled and fits only the road collider") {
    const lcd::Model model = lcd::loadModel(kRepository / "native/tests/pad_model.glb");
    const std::vector<lcd::GroundLayer> raw = lcd::modelGroundLayers(model, false).value();
    const std::vector<lcd::GroundLayer> fitted = lcd::modelGroundLayers(model, true).value();
    const std::vector<lcd::GroundLayer> scan = lcd::modelGroundLayers(model, true, true).value();
    REQUIRE(fitted.size() == scan.size());
    CHECK(sameCorners(fitted.front(), scan.front()));
    CHECK_FALSE(sameCorners(raw.front(), scan.front()));
    int moved = 0;
    for (const char* name : {"Track_Surface_Runoff", "Track_Surface_Gravel", "Track_Surface_Grass"}) {
        const lcd::GroundLayer* r = layerNamed(raw, name);
        const lcd::GroundLayer* f = layerNamed(fitted, name);
        const lcd::GroundLayer* s = layerNamed(scan, name);
        REQUIRE(r);
        REQUIRE(f);
        REQUIRE(s);
        CAPTURE(name);
        if (!sameCorners(*f, *r))
            moved++;
        // Every corner kept with scanRunoff is one the model has, at its height
        for (const lcd::Vector3& c : s->corners) {
            bool found = false;
            for (const lcd::Vector3& o : r->corners)
                if (std::abs(o.x - c.x) < 1e-6 && std::abs(o.z - c.z) < 1e-6 && std::abs(o.y - c.y) < 1e-6) {
                    found = true;
                    break;
                }
            if (!found) {
                // A piece cut off the road: it lies in its face's plane, so on one of the model's faces
                bool on = false;
                for (std::size_t t = 0; t + 2 < r->corners.size() && !on; t += 3) {
                    const lcd::Vector3& a = r->corners[t];
                    const lcd::Vector3& b = r->corners[t + 1];
                    const lcd::Vector3& d = r->corners[t + 2];
                    const double det = (b.x - a.x) * (d.z - a.z) - (b.z - a.z) * (d.x - a.x);
                    if (std::abs(det) < 1e-12)
                        continue;
                    const double u = ((c.x - a.x) * (d.z - a.z) - (c.z - a.z) * (d.x - a.x)) / det;
                    const double v = ((b.x - a.x) * (c.z - a.z) - (b.z - a.z) * (c.x - a.x)) / det;
                    if (u < -1e-4 || v < -1e-4 || u + v > 1 + 1e-4)
                        continue;
                    on = std::abs(a.y + u * (b.y - a.y) + v * (d.y - a.y) - c.y) < 1e-6;
                }
                CHECK(on);
            }
        }
    }
    CHECK(moved > 0);
}

// `ownGround` (upstream's `fromTrackRoot`): the ground beside the road isn't cut away where it lies over it. The road
// is fitted as before, and with `scanRunoff` every band keeps exactly the model's own corners
TEST_CASE("a circuit's own ground isn't cut off its road") {
    const lcd::Model model = lcd::loadModel(kRepository / "native/tests/pad_model.glb");
    const std::vector<lcd::GroundLayer> raw = lcd::modelGroundLayers(model, false).value();
    const std::vector<lcd::GroundLayer> cut = lcd::modelGroundLayers(model, true, true).value();
    const std::vector<lcd::GroundLayer> own = lcd::modelGroundLayers(model, true, true, true).value();
    REQUIRE(own.size() == raw.size());
    CHECK(sameCorners(own.front(), cut.front()));
    std::size_t shorter = 0;
    for (std::size_t i = 1; i < raw.size(); i++) {
        CAPTURE(raw[i].name);
        CHECK(sameCorners(own[i], raw[i]));
        shorter += sameCorners(cut[i], raw[i]) ? 0U : 1U;
    }
    // The model has ground over its road, so the check above says something
    CHECK(shorter > 0);
}
