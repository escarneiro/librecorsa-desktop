#include "content/circuit_ground.hpp"
#include "content/model.hpp"
#include "content/pit_road.hpp"
#include "content/three_tree.hpp"
#include "content/track_file.hpp"
#include "content/visual_road.hpp"
#include "sim/autopilot_edges.hpp"
#include "sim/mesh_ground.hpp"
#include "sim/track.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <bit>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace {

using Json = nlohmann::json;

const std::filesystem::path kRepository = LCD_REPOSITORY;

/// FNV-1a over the float32 values' bytes, as tools/visual-road-reference.ts hashes them
std::uint32_t hashOf(const lcd::MeshPart& part) {
    std::uint32_t h = 0x811c9dc5u;
    for (const lcd::Vertex& v : part.vertices)
        for (const float value : v.position) {
            unsigned char bytes[4];
            std::memcpy(bytes, &value, 4);
            for (const unsigned char b : bytes)
                h = (h ^ b) * 0x01000193u;
        }
    return h;
}

/// The made-up pieces, hung under the drawn model as the tool hangs them
void addPieces(lcd::Model& model, const Json& pieces) {
    const auto parent = std::ranges::find(model.nodes, "Track_Model", &lcd::Node::name) - model.nodes.begin();
    for (const Json& piece : pieces) {
        lcd::MeshPart part;
        const auto& numbers = piece.at("positions");
        for (std::size_t i = 0; i + 2 < numbers.size(); i += 3)
            part.vertices.emplace_back().position = {numbers[i].get<float>(), numbers[i + 1].get<float>(),
                                                     numbers[i + 2].get<float>()};
        part.indices = piece.at("indices").get<std::vector<std::uint32_t>>();
        part.geometry = piece.at("name").get<std::string>();
        part.material = static_cast<std::size_t>(std::ranges::find(model.materials,
                                                                   piece.at("material").get<std::string>(),
                                                                   &lcd::Material::name) -
                                                 model.materials.begin());
        REQUIRE(*part.material < model.materials.size());
        model.meshes.push_back({part.geometry, {}, {part}});
        lcd::Node node{};
        node.name = part.geometry;
        for (const std::size_t i : {0u, 5u, 10u, 15u})
            node.local[i] = 1.0;
        node.parent = static_cast<std::size_t>(parent);
        node.mesh = model.meshes.size() - 1;
        model.nodes[static_cast<std::size_t>(parent)].children.push_back(model.nodes.size());
        model.nodes.push_back(node);
    }
}

} // namespace

TEST_CASE("a circuit's drawn road is laid on its ground as the web lays it") {
    // LCD_VISUAL_REFERENCE: what the tool made of a circuit of one's own (CIRCUIT=, MODEL=), never committed
    const char* own = std::getenv("LCD_VISUAL_REFERENCE");
    std::ifstream in(own ? std::filesystem::path(own) : kRepository / "native/tests/visual_road_reference.json");
    REQUIRE(in.is_open());
    const Json reference = Json::parse(in);
    for (const Json& expected : reference.at("cases")) {
        const std::filesystem::path circuit =
            expected.contains("circuit") ? std::filesystem::path(expected["circuit"].get<std::string>())
                                         : kRepository / "test-content/tracks/test_pad/track_data.json";
        const std::filesystem::path file = expected.contains("file")
                                               ? std::filesystem::path(expected["file"].get<std::string>())
                                               : kRepository / "native/tests/pad_model.glb";
        lcd::Model model = lcd::loadModel(file);
        if (expected.contains("keepShape"))
            for (lcd::Node& node : model.nodes)
                if (node.name == expected["keepShape"].get<std::string>())
                    node.extras = R"({"keepShape":true})";
        if (expected.value("pieces", false))
            addPieces(model, reference.at("pieces"));
        const lcd::TrackData data = lcd::loadTrack(circuit);
        // With "colliders", the ground the game lays it on (the pit road's in it), else the model's own
        const lcd::CircuitColliders colliders =
            expected.value("colliders", false) ? lcd::circuitColliders(model, lcd::Track(data)) : lcd::CircuitColliders{};
        lcd::MeshGround modelGround(lcd::modelGroundLayers(model, true).value(), data.surfaces, true);
        lcd::MeshGround& ground = colliders.ground ? *colliders.ground : modelGround;
        // A circuit of one's own also gives the autopilot's edges on that ground (its road may be banked)
        if (expected.contains("edges")) {
            const lcd::Track track(data);
            const lcd::AutopilotEdges edges = lcd::autopilotEdges(track, ground);
            for (const auto& [name, ours] :
                 {std::pair{"left", &edges.left}, std::pair{"right", &edges.right},
                  std::pair{"leftKerb", &edges.leftKerb}, std::pair{"rightKerb", &edges.rightKerb}}) {
                const Json& theirs = expected["edges"].at(name);
                REQUIRE(ours->size() == theirs.size());
                for (std::size_t i = 0; i < ours->size(); i++) {
                    INFO(std::string(name) << " " << i);
                    CHECK(std::bit_cast<std::uint32_t>((*ours)[i]) ==
                          std::bit_cast<std::uint32_t>(static_cast<float>(theirs[i].get<double>())));
                }
            }
        }
        lcd::fitVisualRoad(model, ground, expected.at("roadMaterials").get<std::vector<std::string>>());

        // The drawn meshes, the first object of each geometry, as the tool lists them
        const lcd::ThreeTree tree = lcd::threeTree(model, "CircuitTrack");
        std::vector<std::pair<std::string, const lcd::MeshPart*>> drawn;
        std::vector<bool> lying;
        std::set<std::string> seen;
        tree.traverse([&](std::size_t top) {
            if (tree.objects[top].name != "Track_Model")
                return;
            tree.traverse(top, [&](std::size_t o) {
                const lcd::ThreeObject& object = tree.objects[o];
                if (object.mesh &&
                    seen.insert(model.meshes[*object.mesh].parts[object.part].geometry).second) {
                    drawn.emplace_back(object.name, &model.meshes[*object.mesh].parts[object.part]);
                    const std::vector<bool>& found = model.nodes[*object.node].onGround;
                    lying.push_back(object.part < found.size() && found[object.part]);
                }
            });
        });
        // Parts Three.js gives one geometry are fitted once, and drawn so everywhere
        for (const lcd::Mesh& one : model.meshes)
            for (const lcd::MeshPart& part : one.parts)
                for (const lcd::Mesh& other : model.meshes)
                    for (const lcd::MeshPart& copy : other.parts)
                        if (&copy != &part && copy.geometry == part.geometry) {
                            INFO(one.name << " and " << other.name);
                            REQUIRE(copy.vertices.size() == part.vertices.size());
                            for (std::size_t v = 0; v < part.vertices.size(); v++)
                                REQUIRE(copy.vertices[v].position == part.vertices[v].position);
                        }
        const Json& meshes = expected.at("meshes");
        REQUIRE(drawn.size() == meshes.size());
        for (std::size_t i = 0; i < drawn.size(); i++) {
            INFO(file.filename().string() << " " << expected.value("keepShape", "") << " " << drawn[i].first);
            CHECK(drawn[i].first == meshes[i].at("name").get<std::string>());
            CHECK(drawn[i].second->vertices.size() == meshes[i].at("count").get<std::size_t>());
            CHECK(hashOf(*drawn[i].second) == meshes[i].at("hash").get<std::uint32_t>());
            CHECK(lying[i] == meshes[i].at("onGround").get<bool>());
        }
    }
}
