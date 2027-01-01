#include "content/city_streets.hpp"
#include "content/three_tree.hpp"
#include "core/matrix.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>

namespace {

/// One triangle 3 m along x and z from (2000.25, 5, -1000.5), its node at (0.5, 0, 0)
lcd::Model road(const char* material) {
    lcd::Model out;
    out.materials.emplace_back().name = material;
    lcd::MeshPart& part = out.meshes.emplace_back().parts.emplace_back();
    part.material = 0;
    part.vertices = {{{2000.25F, 5, -1000.5F}, {0, 1, 0}, {7, 7}},
                     {{2003.25F, 5, -1000.5F}, {0, 1, 0}, {7, 7}},
                     {{2000.25F, 5, -997.5F}, {0, 1, 0}, {7, 7}}};
    part.indices = {0, 2, 1};
    lcd::Node& node = out.nodes.emplace_back();
    node.local = lcd::placement({0.5, 0, 0}, {});
    node.mesh = 0;
    out.roots = {0};
    out.scenes.push_back({"", "", {0}});
    out.shownScene = 0;
    return out;
}

} // namespace

TEST_CASE("a city's asphalt and markings have one picture to a metre, counted from near by") {
    for (const char* name : {"Asphalt1_Road", "LaneMarking12_Marking"}) {
        lcd::Model model = road(name);
        lcd::layCityRoad(model);
        const std::vector<lcd::Vertex>& v = model.meshes[0].parts[0].vertices;
        CHECK(v[0].uv == std::array{0.75F, 0.5F});
        CHECK(v[1].uv == std::array{3.75F, 0.5F});
        CHECK(v[2].uv == std::array{0.75F, 3.5F});
    }
    for (const char* name : {"Kerb_Paint", "Asphalt_Road", "Asphalt1", "Asphalt1Road", "Old_Asphalt1_Road"}) {
        lcd::Model model = road(name);
        lcd::layCityRoad(model);
        CHECK(model.meshes[0].parts[0].vertices[0].uv == std::array{7.0F, 7.0F});
    }
}

TEST_CASE("a street that ends has a row of barriers across it") {
    lcd::Model model = road("Asphalt1_Road");
    lcd::closeStreets(model, {});
    CHECK(model.nodes.size() == 1);
    // Out to the south (+z), 8.24 m wide with what runs on past the kerbs: four of them, 2.06 m apart
    const lcd::ClosedStreet south{{100, 3, 50}, 0, 1, 3.24};
    lcd::closeStreets(model, std::array{south});
    REQUIRE(model.nodes.size() == 2);
    CHECK(model.roots == std::vector<std::size_t>{0, 1});
    // Whatever walks the circuit finds them
    const lcd::ThreeTree tree = lcd::threeTree(model, "");
    CHECK(std::ranges::any_of(tree.objects, [](const lcd::ThreeObject& o) { return o.name == "Road_Closures"; }));
    const lcd::Mesh& mesh = model.meshes[*model.nodes[1].mesh];
    REQUIRE(mesh.parts.size() == 2);
    CHECK(model.nodes[1].casts == std::vector<bool>{true, true});
    std::array<float, 3> low{1e9F, 1e9F, 1e9F};
    std::array<float, 3> high{-1e9F, -1e9F, -1e9F};
    for (const lcd::MeshPart& part : mesh.parts) {
        // Two barriers of 4 x 4 sides and a top
        CHECK(part.vertices.size() == 2 * 17 * 4);
        for (const lcd::Vertex& v : part.vertices)
            for (std::size_t i = 0; i < 3; i++) {
                low[i] = std::min(low[i], v.position[i]);
                high[i] = std::max(high[i], v.position[i]);
            }
        // Faces turn outwards: against the middle of their own barrier, whichever it is
        for (std::size_t i = 0; i < part.indices.size(); i += 3) {
            const auto at = [&](std::size_t k) {
                const auto& p = part.vertices[part.indices[i + k]].position;
                return lcd::Vector3{p[0], p[1], p[2]};
            };
            const lcd::Vector3 n = lcd::cross(at(1) - at(0), at(2) - at(0));
            const auto& kept = part.vertices[part.indices[i]].normal;
            CHECK(n.x * kept[0] + n.y * kept[1] + n.z * kept[2] > 0.0);
            const double middle = 100.0 + (std::round((at(0).x - 100.0) / 2.06 - 0.5) + 0.5) * 2.06;
            CHECK(n.x * (at(0).x - middle) + n.y * (at(0).y - 3.2) + n.z * (at(0).z - 50.3) > 0.0);
        }
    }
    CHECK(low[0] == doctest::Approx(100 - 1.5 * 2.06 - 1.0));
    CHECK(high[0] == doctest::Approx(100 + 1.5 * 2.06 + 1.0));
    CHECK(low[1] == doctest::Approx(2.96));
    CHECK(high[1] == doctest::Approx(3.86));
    // Its near face on the map's edge
    CHECK(low[2] == doctest::Approx(50.0));
    CHECK(high[2] == doctest::Approx(50.6));
    CHECK(model.materials[1].baseColor[0] > 3 * model.materials[1].baseColor[1]);
}
