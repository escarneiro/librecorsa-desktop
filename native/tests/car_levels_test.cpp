// The other cars' plainer geometry: that of the middle distance against the web's own numbers
// (tools/car-levels-reference.ts)
#include "content/car_levels.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <string>

using namespace lcd;
using Json = nlohmann::json;

namespace {

const Json& reference() {
    static const Json all =
        Json::parse(std::ifstream(LCD_REPOSITORY "/native/tests/car_levels_reference.json"));
    return all;
}

/// The tool's `random`
class Mulberry {
public:
    explicit Mulberry(std::uint32_t seed) : seed_(seed) {}
    double next() {
        seed_ += 0x6d2b79f5U;
        std::uint32_t t = (seed_ ^ (seed_ >> 15)) * (1U | seed_);
        t = (t + (t ^ (t >> 7)) * (61U | t)) ^ t;
        return (t ^ (t >> 14)) / 4294967296.0;
    }

private:
    std::uint32_t seed_;
};

/// As the tool's
MeshPart madeSheet(std::uint32_t across, std::uint32_t along, double rough, std::uint32_t of) {
    Mulberry random(of);
    MeshPart out;
    for (std::uint32_t j = 0; j <= along; j++)
        for (std::uint32_t i = 0; i <= across; i++) {
            const double u = static_cast<double>(i) / across;
            const double y = (u < 0.5 ? 1 : -1) * u * (1 - u) * (1 - 2 * u) * 8 + rough * random.next();
            out.vertices.push_back({{static_cast<float>(4 * u * (1 - u)), static_cast<float>(y),
                                     static_cast<float>((4.0 * j) / along)},
                                    {},
                                    {}});
        }
    for (std::uint32_t j = 0; j < along; j++)
        for (std::uint32_t i = 0; i < across; i++) {
            const std::uint32_t a = j * (across + 1) + i;
            for (const std::uint32_t v : {a, a + 1, a + across + 1, a + 1, a + across + 2, a + across + 1})
                out.indices.push_back(v);
        }
    return out;
}

std::uint32_t hashOf(const std::vector<std::uint32_t>& values) {
    std::uint32_t hash = 2166136261U;
    for (const std::uint32_t v : values)
        hash = (hash ^ v) * 16777619U;
    return hash;
}

Model carOf(std::vector<MeshPart> parts) {
    Model out;
    for (MeshPart& part : parts) {
        Node& node = out.nodes.emplace_back();
        node.name = "PART";
        node.local = placement({}, {});
        node.mesh = out.meshes.size();
        out.meshes.push_back({"", "", {std::move(part)}});
    }
    return out;
}

} // namespace

TEST_CASE("car levels: from the middle distance on, the triangles that the web keeps") {
    REQUIRE(reference()["sheets"].size() == 28);
    int kept = 0;
    for (const Json& sheet : reference()["sheets"]) {
        const MeshPart part =
            madeSheet(sheet["across"].get<std::uint32_t>(), sheet["along"].get<std::uint32_t>(),
                      sheet["rough"].get<double>(), sheet["of"].get<std::uint32_t>());
        CAPTURE(sheet.dump());
        const auto left = plainer(part, sheet["ratio"].get<double>());
        const std::size_t triangles = sheet["triangles"].get<std::size_t>();
        REQUIRE(left.has_value() == (triangles > 0));
        if (!left)
            continue;
        kept++;
        CHECK(left->size() == triangles * 3);
        CHECK(hashOf(*left) == sheet["kept"].get<std::uint32_t>());
    }
    CHECK(kept >= 8);
}

TEST_CASE("car levels: a car far away is some thousands of triangles, without what can't be seen there") {
    // A body, a bolt on it, and a tyre
    MeshPart bolt = madeSheet(8, 8, 0.0, 1);
    for (Vertex& v : bolt.vertices)
        for (float& x : v.position)
            x *= 0.01F;
    Model model = carOf({madeSheet(120, 100, 0.001, 6), bolt, madeSheet(40, 40, 0.004, 2)});
    model.nodes[2].name = "FL_TYRE";
    const CarLevels levels = carLevels(model);
    REQUIRE(levels.meshes.size() == 3);
    const CarLevels::Part& body = levels.meshes[0][0];
    const CarLevels::Part& small = levels.meshes[1][0];
    const CarLevels::Part& tyre = levels.meshes[2][0];
    // As the web's, by share
    CHECK(body.middle == plainer(model.meshes[0].parts[0], 0.22));
    CHECK(tyre.middle == plainer(model.meshes[2].parts[0], 0.30));
    CHECK(tyre.middle != plainer(model.meshes[2].parts[0], 0.22));
    CHECK_FALSE(small.middle);
    CHECK(small.far.empty());
    CHECK_FALSE(body.far.empty());
    CHECK_FALSE(tyre.far.empty());
    const LevelSizes sizes = sizesOf(model, levels);
    CHECK(sizes.whole == 24000 + 128 + 3200);
    CHECK(sizes.middle == body.middle->size() / 3 + 128 + tyre.middle->size() / 3);
    CHECK(sizes.far == (body.far.size() + tyre.far.size()) / 3);
    CHECK(sizes.far < 5000);
    // The same vertices, only fewer triangles
    for (const std::uint32_t v : body.far)
        CHECK(v < model.meshes[0].parts[0].vertices.size());

    // A node that makes its part larger lets less of it go
    model.nodes[1].local[0] = model.nodes[1].local[5] = model.nodes[1].local[10] = 100.0;
    CHECK_FALSE(carLevels(model).meshes[1][0].far.empty());
}

TEST_CASE("car levels: from far away a part may be off by a fiftieth of the car's size, and no more") {
    // About 4 m long: one of 4 cm goes, one of 16 cm stays
    const auto bolt = [](float times) {
        MeshPart out = madeSheet(8, 8, 0.0, 1);
        for (Vertex& v : out.vertices)
            for (float& x : v.position)
                x *= times;
        return out;
    };
    const CarLevels levels = carLevels(carOf({madeSheet(40, 40, 0.004, 2), bolt(0.01F), bolt(0.04F)}));
    CHECK(levels.meshes[1][0].far.empty());
    CHECK_FALSE(levels.meshes[2][0].far.empty());
}

TEST_CASE("car levels: a part whose triangles share no vertices gets plainer too") {
    const MeshPart smooth = madeSheet(40, 40, 0.0, 1);
    MeshPart faceted;
    for (const std::uint32_t v : smooth.indices) {
        faceted.indices.push_back(static_cast<std::uint32_t>(faceted.vertices.size()));
        faceted.vertices.push_back(smooth.vertices[v]);
    }
    CHECK_FALSE(plainer(faceted, 0.22));
    const CarLevels levels = carLevels(carOf({faceted}));
    REQUIRE(levels.meshes[0][0].middle);
    CHECK(levels.meshes[0][0].middle->size() < faceted.indices.size() / 2);
}

TEST_CASE("car levels: a mesh that nothing draws, and one without triangles") {
    Model model = carOf({madeSheet(40, 40, 0.004, 2), madeSheet(40, 40, 0.004, 2)});
    model.nodes[0].mesh.reset();
    model.meshes[1].parts[0].indices.clear();
    const CarLevels levels = carLevels(model);
    for (const auto& mesh : levels.meshes) {
        CHECK_FALSE(mesh[0].middle);
        CHECK(mesh[0].far.empty());
    }
}

/// What it does to real cars: LCD_LEVELS_CARS=a.glb:b.glb
TEST_CASE("car levels: sizes probe") {
    const char* files = std::getenv("LCD_LEVELS_CARS");
    if (files == nullptr)
        return;
    std::istringstream list(files);
    for (std::string file; std::getline(list, file, ':');) {
        const Model model = loadModel(file);
        const auto start = std::chrono::steady_clock::now();
        const CarLevels levels = carLevels(model);
        const double ms =
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
        const LevelSizes sizes = sizesOf(model, levels);
        std::size_t draws = 0;
        std::size_t farDraws = 0;
        for (const Node& node : model.nodes)
            if (node.mesh)
                for (const CarLevels::Part& part : levels.meshes[*node.mesh]) {
                    draws++;
                    farDraws += part.far.empty() ? 0 : 1;
                }
        std::printf("%s: %zu triangles, %zu, %zu; %zu parts, %zu far away; %.0f ms\n", file.c_str(),
                    sizes.whole, sizes.middle, sizes.far, draws, farDraws, ms);
    }
}
