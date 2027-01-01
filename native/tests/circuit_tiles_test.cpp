#include "render/circuit_tiles.hpp"

#include "core/matrix.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <filesystem>
#include <set>
#include <string>
#include <vector>

using namespace lcd;

namespace {

/// A metre's cube at `x`, in a node of its own
std::size_t addCube(Model& model, double x, const std::string& extras,
                    std::optional<std::size_t> parent = {}) {
    Mesh mesh;
    MeshPart part;
    for (const float corner : {0.0F, 1.0F})
        part.vertices.push_back({{corner, corner, corner}, {0.0F, 1.0F, 0.0F}, {0.0F, 0.0F}});
    mesh.parts.push_back(part);
    model.meshes.push_back(mesh);
    Node node;
    node.local = placement({parent ? 0.0 : x, 0.0, 0.0}, {});
    node.mesh = model.meshes.size() - 1;
    node.extras = extras;
    node.parent = parent;
    model.nodes.push_back(node);
    const std::size_t n = model.nodes.size() - 1;
    if (parent)
        model.nodes[*parent].children.push_back(n);
    else
        model.roots.push_back(n);
    return n;
}

std::set<std::size_t> hiddenAt(const CircuitTiles& tiles, SceneryPicker& picker, float x,
                               double reach = 1.0) {
    picker.pick(tiles.tiles, {x, 0.0F, 0.0F}, reach);
    std::vector<std::size_t> out{99};
    hiddenByTiles(tiles, picker, out);
    CHECK(out.front() == 99);
    return {out.begin() + 1, out.end()};
}

} // namespace

TEST_CASE("a circuit's own meshes with levels: the nearer one near by, the plainer one further, none past "
          "the end") {
    Model model;
    const std::size_t near = addCube(model, 0.0, R"({"tile":"Rail:0","level":0,"from":0})");
    const std::size_t under = addCube(model, 0.0, "", near);
    // Elsewhere: only the first level is measured
    const std::size_t far = addCube(model, 50.0, R"({"tile":"Rail:0","level":1,"from":150,"until":1800})");
    const std::size_t always = addCube(model, 0.0, R"({"tile":"Post"})");
    addCube(model, 0.0, R"({"tile":"Half","level":0})");
    Node gone;
    gone.hidden = true;
    gone.extras = R"({"tile":"Collider:0","level":0,"from":0})";
    model.nodes.push_back(gone);
    model.roots.push_back(model.nodes.size() - 1);
    addCube(model, 0.0, "", model.nodes.size() - 1);

    const CircuitTiles tiles = circuitTiles(model);
    REQUIRE(tiles.tiles.size() == 1);
    REQUIRE(tiles.nodes.size() == 1);
    CHECK(tiles.nodes[0] == std::vector<std::vector<std::size_t>>{{near, under}, {far}});
    CHECK(tiles.tiles[0].end == 1800.0);

    SceneryPicker picker;
    // Measured to the box round the first level (0 to 1 m)
    CHECK(hiddenAt(tiles, picker, 0.5F) == std::set{far});
    CHECK(hiddenAt(tiles, picker, 149.0F) == std::set{far});
    CHECK(hiddenAt(tiles, picker, 152.0F) == std::set{near, under});
    // 8 % nearer before it changes back
    CHECK(hiddenAt(tiles, picker, 140.0F) == std::set{near, under});
    CHECK(hiddenAt(tiles, picker, 137.0F) == std::set{far});
    // Further for the trees' reach
    CHECK(hiddenAt(tiles, picker, 170.0F, 1.25) == std::set{far});
    CHECK(hiddenAt(tiles, picker, 1802.0F) == std::set{near, under, far});
    CHECK(hiddenAt(tiles, picker, 1700.0F) == std::set{near, under, far});
    CHECK(hiddenAt(tiles, picker, 1650.0F) == std::set{near, under});
    CHECK_FALSE(hiddenAt(tiles, picker, 0.0F).contains(always));
}

TEST_CASE("a circuit without levels has no tiles") {
    Model model;
    addCube(model, 0.0, "");
    addCube(model, 5.0, R"({"tile":3,"level":0,"from":0})");
    CHECK(circuitTiles(model).empty());
}

TEST_CASE("the Nordschleife's rails, posts and road have levels") {
    const std::filesystem::path file =
        LCD_REPOSITORY "/def-content/shipped/librecorsa.nordschleife/nordschleife/nordschleife.glb";
    if (!std::filesystem::exists(file))
        return;
    const Model model = loadModel(file);
    const CircuitTiles tiles = circuitTiles(model);
    CHECK(tiles.tiles.size() > 300);
    std::size_t nodes = 0;
    for (const auto& levels : tiles.nodes)
        for (const auto& level : levels)
            nodes += level.size();
    MESSAGE(tiles.tiles.size() << " tiles, " << nodes << " nodes");
    SceneryPicker picker;
    std::vector<std::size_t> hidden;
    const auto& first = tiles.tiles.front();
    picker.pick(tiles.tiles, first.centre, 1.0);
    hiddenByTiles(tiles, picker, hidden);
    // Most of a 20 km lap is far away
    CHECK(hidden.size() > nodes / 2);
    CHECK(hidden.size() < nodes);
}
