#include "content/circuit_ground.hpp"
#include "content/model.hpp"
#include "content/seam_fill.hpp"
#include "content/stored_number.hpp"
#include "content/three_tree.hpp"
#include "content/track_file.hpp"
#include "content/visual_road.hpp"
#include "sim/mesh_ground.hpp"
#include "sim/track.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace {

using Json = nlohmann::json;

const std::filesystem::path kRepository = LCD_REPOSITORY;

/// FNV-1a over the values' bytes, as tools/seam-fill-reference.ts hashes them
template <typename T>
std::uint32_t hashOf(const std::vector<T>& values) {
    std::uint32_t h = 0x811c9dc5u;
    for (const T value : values) {
        unsigned char bytes[sizeof(T)];
        std::memcpy(bytes, &value, sizeof(T));
        for (const unsigned char b : bytes)
            h = (h ^ b) * 0x01000193u;
    }
    return h;
}

/// The lap as the scene builder gives it: every sample, half its width and 15 m more
std::vector<lcd::LapReach> lapOf(const lcd::Track& track) {
    std::vector<lcd::LapReach> out;
    for (const lcd::TrackSample& s : track.samples())
        out.push_back({s.position.x, s.position.z, s.width / 2 + 15});
    return out;
}

} // namespace

TEST_CASE("a circuit's road seams are filled as the web fills them") {
    // LCD_SEAM_REFERENCE: what the tool made of a circuit of one's own (CIRCUIT=, MODEL=), never committed
    const char* own = std::getenv("LCD_SEAM_REFERENCE");
    std::ifstream in(own ? std::filesystem::path(own) : kRepository / "native/tests/seam_fill_reference.json");
    REQUIRE(in.is_open());
    const Json reference = Json::parse(in);
    for (const Json& expected : reference.at("cases")) {
        const auto roadMaterials = expected.at("roadMaterials").get<std::vector<std::string>>();
        INFO("road materials " << expected["roadMaterials"].dump() << (expected.contains("file") ? " " : "")
                               << (expected.contains("file") ? expected["file"].get<std::string>() : std::string()));
        const bool pad = expected.value("pad", false);
        const std::filesystem::path file = expected.contains("file") ? std::filesystem::path(expected["file"].get<std::string>())
                                           : pad                     ? kRepository / "native/tests/pad_model.glb"
                                                                     : kRepository / "native/tests/seam_models.glb";
        lcd::Model model = lcd::loadModel(file);
        std::optional<std::vector<lcd::LapReach>> lap;
        if (expected.value("fitted", false)) {
            const std::filesystem::path circuit = expected.contains("circuit")
                                                      ? std::filesystem::path(expected["circuit"].get<std::string>())
                                                      : kRepository / "test-content/tracks/test_pad/track_data.json";
            const lcd::TrackData data = lcd::loadTrack(circuit);
            lcd::MeshGround ground(lcd::modelGroundLayers(model, true).value(), data.surfaces, true);
            lcd::fitVisualRoad(model, ground, roadMaterials);
            lap = lapOf(lcd::Track(data));
        } else if (expected.contains("lap")) {
            lap.emplace();
            for (const Json& p : expected["lap"])
                lap->push_back({p.at("x").get<double>(), p.at("z").get<double>(), p.at("reach").get<double>()});
        }
        // Which `Track_Model` each is, by order, before any strip is added
        const lcd::ThreeTree tree = lcd::threeTree(model, "CircuitTrack");
        std::vector<std::size_t> trackModels;
        tree.traverse([&](std::size_t o) {
            if (tree.objects[o].name == "Track_Model")
                trackModels.push_back(*tree.objects[o].node);
        });
        // A circuit's own normals, which meshopt's filters decode a step of 1/127 apart here and in the browser for
        // some of them (model_test): its surfaces' stored normals as Three.js decoded them, put in their place
        for (const Json& theirs : expected.at("meshes")) {
            if (!theirs.contains("hostNormals") || theirs["hostNormals"].is_null())
                continue;
            std::string host = theirs.at("name").get<std::string>();
            host.resize(host.size() - std::string_view("_seam_fill").size());
            const auto object = std::ranges::find_if(tree.objects, [&](const lcd::ThreeObject& o) { return o.name == host && o.mesh; });
            REQUIRE(object != tree.objects.end());
            lcd::MeshPart& part = model.meshes[*object->mesh].parts[object->part];
            const Json& values = theirs["hostNormals"];
            REQUIRE(values.size() == part.vertices.size() * 3);
            std::size_t apart = 0;
            for (std::size_t i = 0; i < part.vertices.size(); i++)
                for (std::size_t c = 0; c < 3; c++) {
                    const double value = values[i * 3 + c].get<double>();
                    apart += lcd::storedValue(part.vertices[i].normal[c], part.normalType, part.normalNormalized) != value ? 1 : 0;
                    part.vertices[i].normal[c] = static_cast<float>(value);
                }
            MESSAGE(host << ": " << apart << " of " << values.size() << " stored normal values decoded apart");
        }
        const std::size_t nodesBefore = model.nodes.size();
        const int laid = lcd::fillRoadSeams(model, roadMaterials, lap);
        CHECK(laid == expected.at("laid").get<int>());
        const Json& meshes = expected.at("meshes");
        REQUIRE(model.nodes.size() - nodesBefore == meshes.size());
        for (std::size_t i = 0; i < meshes.size(); i++) {
            const Json& theirs = meshes[i];
            const lcd::Node& node = model.nodes[nodesBefore + i];
            const lcd::MeshPart& part = model.meshes[*node.mesh].parts.front();
            INFO("strip mesh " << i << " " << theirs.at("name").get<std::string>());
            CHECK(node.name == theirs.at("name").get<std::string>());
            CHECK(model.meshes[*node.mesh].name == node.name);
            const auto at = std::ranges::find(trackModels, node.parent.value());
            CHECK(at - trackModels.begin() == theirs.at("model").get<std::ptrdiff_t>());
            CHECK((part.material ? model.materials[*part.material].name : std::string()) ==
                  theirs.at("material").get<std::string>());
            CHECK(Json::parse(node.extras) == theirs.at("userData"));
            REQUIRE(part.vertices.size() == theirs.at("count").get<std::size_t>());
            CHECK(part.indices.size() == theirs.at("triangles").get<std::size_t>() * 3);
            std::vector<float> positions;
            std::vector<float> normals;
            std::vector<float> uvs;
            for (const lcd::Vertex& v : part.vertices) {
                positions.insert(positions.end(), v.position.begin(), v.position.end());
                normals.insert(normals.end(), v.normal.begin(), v.normal.end());
                uvs.insert(uvs.end(), v.uv.begin(), v.uv.end());
            }
            CHECK(hashOf(positions) == theirs.at("positions").get<std::uint32_t>());
            CHECK(hashOf(normals) == theirs.at("normals").get<std::uint32_t>());
            if (theirs.at("uvs").is_null())
                CHECK(part.uvType == 0);
            else
                CHECK(hashOf(uvs) == theirs.at("uvs").get<std::uint32_t>());
            CHECK(hashOf(part.indices) == theirs.at("indices").get<std::uint32_t>());
        }
    }
}

TEST_CASE("a filled model is drawn with its strips: each a mesh under its Track_Model, in its surface's material") {
    lcd::Model model = lcd::loadModel(kRepository / "native/tests/seam_models.glb");
    const std::size_t nodes = model.nodes.size();
    const std::size_t meshes = model.meshes.size();
    const int laid = lcd::fillRoadSeams(model, {"asph", "asph2"});
    REQUIRE(laid > 0);
    REQUIRE(model.nodes.size() > nodes);
    CHECK(model.meshes.size() - meshes == model.nodes.size() - nodes);
    const std::vector<lcd::Matrix> world = model.worldMatrices();
    for (std::size_t n = nodes; n < model.nodes.size(); n++) {
        const lcd::Node& node = model.nodes[n];
        REQUIRE(node.parent);
        CHECK(model.nodes[*node.parent].name == "Track_Model");
        CHECK(std::ranges::count(model.nodes[*node.parent].children, n) == 1);
        // A geometry of its own: nothing done to another mesh reaches it
        const std::string& key = model.meshes[*node.mesh].parts.front().geometry;
        std::size_t sharing = 0;
        for (const lcd::Mesh& mesh : model.meshes)
            for (const lcd::MeshPart& part : mesh.parts)
                sharing += part.geometry == key ? 1 : 0;
        CHECK(sharing == 1);
        CHECK(world[n] == world[*node.parent]);
    }
    // Nothing without road materials
    lcd::Model plain = lcd::loadModel(kRepository / "native/tests/seam_models.glb");
    CHECK(lcd::fillRoadSeams(plain, {}) == 0);
    CHECK(plain.nodes.size() == nodes);
}

TEST_CASE("a strip has its surface's colours carried on") {
    lcd::Model model = lcd::loadModel(kRepository / "native/tests/seam_models.glb");
    const std::vector<lcd::Matrix> before = model.worldMatrices();
    // Even over the world, a colour of its own along each axis: a strip within the surface's reach goes on
    // the same
    const auto colourAt = [](const lcd::Matrix& world, const lcd::Vertex& v) {
        const lcd::Vector3 p = lcd::transformed({v.position[0], v.position[1], v.position[2]}, world);
        return std::array{0.5 + p.x / 4000.0, 0.5 - p.z / 4000.0, 0.25, 0.75};
    };
    std::size_t plain = 0;
    // A mesh in several places can't fit them all
    std::vector<std::size_t> uses(model.meshes.size());
    for (const lcd::Node& node : model.nodes)
        if (node.mesh)
            uses[*node.mesh]++;
    std::vector<std::string> shared;
    for (const lcd::Node& node : model.nodes)
        if (node.mesh && uses[*node.mesh] > 1)
            shared.push_back(node.name + "_seam_fill");
    for (std::size_t n = 0; n < model.nodes.size(); n++)
        if (const auto& mesh = model.nodes[n].mesh)
            for (lcd::MeshPart& part : model.meshes[*mesh].parts) {
                // One stays without
                if (model.nodes[n].name.starts_with("Terrain_Left")) {
                    plain++;
                    continue;
                }
                part.colours.clear();
                for (const lcd::Vertex& v : part.vertices) {
                    lcd::VertexColour& made = part.colours.emplace_back();
                    std::ranges::transform(colourAt(before[n], v), made.begin(), lcd::storedShare);
                }
            }
    REQUIRE(plain > 0);
    const std::size_t nodes = model.nodes.size();
    REQUIRE(lcd::fillRoadSeams(model, {"asph", "asph2"}) > 0);
    const std::vector<lcd::Matrix> world = model.worldMatrices();
    std::size_t coloured = 0;
    std::size_t without = 0;
    std::size_t apart = 0;
    for (std::size_t n = nodes; n < model.nodes.size(); n++) {
        const lcd::MeshPart& part = model.meshes[*model.nodes[n].mesh].parts.front();
        if (model.nodes[n].name.starts_with("Terrain_Left")) {
            without += part.colours.empty() ? 1 : 0;
            continue;
        }
        REQUIRE(part.colours.size() == part.vertices.size());
        if (std::ranges::find(shared, model.nodes[n].name) != shared.end())
            continue;
        for (std::size_t i = 0; i < part.vertices.size(); i++) {
            const auto wanted = colourAt(world[n], part.vertices[i]);
            coloured++;
            for (std::size_t c = 0; c < 4; c++)
                if (std::abs(part.colours[i][c] / 65535.0 - wanted[c]) > 1e-4) {
                    apart++;
                    break;
                }
        }
    }
    CHECK(without > 0);
    CHECK(coloured > 100);
    CHECK(apart == 0);
}
