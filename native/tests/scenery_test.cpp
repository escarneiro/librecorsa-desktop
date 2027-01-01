#include "content/scenery.hpp"
#include "core/matrix.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using Json = nlohmann::json;
using Shown = lcd::SceneryPicker::Shown;

/// A scenery file put together piece by piece
class File {
public:
    File() {
        // One triangle, 2 m wide and 3 m high, whose top leans half a metre to the front
        json_["asset"] = {{"version", "2.0"}};
        const std::size_t corners = add({-1, 0, 0, 1, 0, 0, 0, 3, 0.5F}, 3);
        const std::size_t facing = add({0, 0, 1, 0, 0, 1, 0, 0, 1}, 3);
        json_["materials"] =
            Json::array({Json{{"name", "leaves"},
                              {"alphaMode", "MASK"},
                              {"alphaCutoff", 0.75},
                              {"extras", {{"alphaPerMip", 0.2}, {"edgeFade", true}}},
                              {"pbrMetallicRoughness", {{"baseColorTexture", {{"index", 0}}}}}},
                         Json{{"name", "bark"}}});
        json_["textures"] = Json::array({Json{{"source", 0}}});
        json_["images"] = Json::array({picture()});
        json_["meshes"] = Json::array();
        for (const int material : {0, 1})
            json_["meshes"].push_back(
                {{"primitives", Json::array({Json{{"attributes", {{"POSITION", corners}, {"NORMAL", facing}}},
                                                  {"material", material}}})}});
        json_["nodes"] = Json::array();
    }

    std::size_t add(const std::vector<float>& numbers, std::size_t each) {
        json_["bufferViews"].push_back(
            {{"buffer", 0}, {"byteOffset", data_.size()}, {"byteLength", numbers.size() * sizeof(float)}});
        const auto* bytes = reinterpret_cast<const std::byte*>(numbers.data());
        data_.insert(data_.end(), bytes, bytes + numbers.size() * sizeof(float));
        json_["accessors"].push_back({{"bufferView", json_["bufferViews"].size() - 1},
                                      {"componentType", 5126},
                                      {"count", numbers.size() / each},
                                      {"type", "VEC" + std::to_string(each)}});
        return json_["accessors"].size() - 1;
    }

    /// @param at accessors, by attribute
    void node(int mesh, const Json& at, const Json& extras = Json::object()) {
        Json made{{"mesh", mesh}, {"extras", extras}};
        if (!at.empty())
            made["extensions"]["EXT_mesh_gpu_instancing"]["attributes"] = at;
        json_["nodes"].push_back(made);
    }

    Json& json() { return json_; }

    std::vector<std::byte> bytes() {
        if (!json_.contains("scenes")) {
            Json all = Json::array();
            std::vector<bool> inside(json_["nodes"].size(), false);
            for (const Json& node : json_["nodes"])
                for (const Json& child : node.value("children", Json::array()))
                    inside[child.get<std::size_t>()] = true;
            for (std::size_t i = 0; i < inside.size(); i++)
                if (!inside[i])
                    all.push_back(i);
            json_["scenes"] = Json::array({Json{{"nodes", all}}});
        }
        json_["extensionsUsed"] = json_["extensionsRequired"] = Json::array({"EXT_mesh_gpu_instancing"});
        json_["buffers"] = Json::array({Json{{"byteLength", data_.size()}}});
        std::string text = json_.dump();
        while (text.size() % 4 != 0)
            text += ' ';
        std::vector<std::byte> data = data_;
        data.resize((data.size() + 3) / 4 * 4);
        std::vector<std::byte> out;
        const auto word = [&](std::size_t value) {
            const auto v = static_cast<std::uint32_t>(value);
            const auto* b = reinterpret_cast<const std::byte*>(&v);
            out.insert(out.end(), b, b + 4);
        };
        word(0x46546C67);
        word(2);
        word(28 + text.size() + data.size());
        word(text.size());
        word(0x4E4F534A);
        const auto* t = reinterpret_cast<const std::byte*>(text.data());
        out.insert(out.end(), t, t + text.size());
        word(data.size());
        word(0x004E4942);
        out.insert(out.end(), data.begin(), data.end());
        return out;
    }

    lcd::Scenery read() { return lcd::parseScenery(bytes()); }

private:
    /// The smallest PNG: one pixel
    Json picture() {
        constexpr std::array<unsigned char, 67> png{
            0x89, 'P',  'N',  'G',  0x0D, 0x0A, 0x1A, 0x0A, 0,    0,    0,   0x0D, 'I',  'H',  'D',  'R',  0,
            0,    0,    1,    0,    0,    0,    1,    8,    6,    0,    0,   0,    0x1F, 0x15, 0xC4, 0x89, 0,
            0,    0,    0x0A, 'I',  'D',  'A',  'T',  0x78, 0x9C, 0x63, 0,   1,    0,    0,    5,    0,    1,
            0x0D, 0x0A, 0x2D, 0xB4, 0,    0,    0,    0,    'I',  'E',  'N', 'D',  0xAE, 0x42, 0x60, 0x82};
        json_["bufferViews"].push_back(
            {{"buffer", 0}, {"byteOffset", data_.size()}, {"byteLength", png.size()}});
        const auto* b = reinterpret_cast<const std::byte*>(png.data());
        data_.insert(data_.end(), b, b + png.size());
        data_.resize((data_.size() + 3) / 4 * 4);
        return {{"bufferView", json_["bufferViews"].size() - 1}, {"mimeType", "image/png"}};
    }

    Json json_;
    std::vector<std::byte> data_;
};

Json level(int number, double from, std::optional<double> until, bool shadow, bool fade = false) {
    Json out{{"tile", "a"}, {"level", number}, {"from", from}, {"shadow", shadow}};
    if (until)
        out["until"] = *until;
    if (fade)
        out["fade"] = true;
    return out;
}

/// Three levels of one tile, whose tree stands at the origin; the last ends at 400 m
lcd::Scenery threeLevels(bool fade, bool ends = true) {
    File file;
    const Json at{{"TRANSLATION", file.add({0, 0, 0}, 3)}};
    file.node(0, at, level(0, 0, 50, false, fade));
    file.json()["nodes"][0]["extras"]["shadowFrom"] = 1;
    file.node(1, at, level(1, 50, 200, true, fade));
    file.node(0, at, level(2, 200, ends ? std::optional(400.0) : std::nullopt, false, fade));
    return file.read();
}

std::vector<std::size_t> levelsAt(lcd::SceneryPicker& picker, const lcd::Scenery& of, float away,
                                  double reach = 1.0) {
    picker.pick(of.tiles, {1.0F + away, 0.0F, 0.0F}, reach);
    std::vector<std::size_t> out;
    for (const Shown& shown : picker.shown())
        out.push_back(shown.level);
    return out;
}

using Levels = std::vector<std::size_t>;

} // namespace

TEST_CASE("a scenery's copies stand where its file says") {
    File file;
    const float half = std::sqrt(0.5F);
    const Json at{{"TRANSLATION", file.add({10, 0, 0, 20, 1, 5}, 3)},
                  {"ROTATION", file.add({0, 0, 0, 1, 0, half, 0, half}, 4)},
                  {"SCALE", file.add({1, 1, 1, 2, 3, 2}, 3)},
                  {"_COLOR_0", file.add({0.5F, 0.25F, 1, 1, 0.75F, 0.125F}, 3)}};
    file.node(0, at, level(0, 0, {}, true));
    file.json()["nodes"][0]["translation"] = {0, 100, 0};
    const lcd::Scenery made = file.read();
    REQUIRE(made.copies.size() == 2);
    CHECK(made.copies[0].rows[0] == std::array{1.0F, 0.0F, 0.0F, 10.0F});
    CHECK(made.copies[0].rows[1] == std::array{0.0F, 1.0F, 0.0F, 100.0F});
    CHECK(made.copies[0].colour == std::array{0.5F, 0.25F, 1.0F, 1.0F});
    CHECK(made.copies[1].colour == std::array{1.0F, 0.75F, 0.125F, 1.0F});
    // Turned a quarter round, twice as wide and three times as high: along x is now against z
    CHECK(made.copies[1].rows[0][0] == doctest::Approx(0.0).scale(1.0));
    CHECK(made.copies[1].rows[2][0] == doctest::Approx(-2.0));
    CHECK(made.copies[1].rows[1][1] == doctest::Approx(3.0));
    CHECK(made.copies[1].rows[0][2] == doctest::Approx(2.0));
    CHECK(made.copies[1].rows[0][3] == 20.0F);
    CHECK(made.copies[1].rows[1][3] == 101.0F);
    CHECK(made.copies[1].rows[2][3] == 5.0F);

    REQUIRE(made.tiles.size() == 1);
    const lcd::Scenery::Tile& tile = made.tiles[0];
    CHECK(tile.levels[0].groups == std::vector{lcd::Scenery::Group{0, 0, 2}});
    // Around both: the first is 2 m wide, the second 9 m high and 4 m deep
    CHECK(tile.low[0] == doctest::Approx(9.0));
    CHECK(tile.high[0] == doctest::Approx(21.0));
    CHECK(tile.low[1] == doctest::Approx(100.0));
    CHECK(tile.high[1] == doctest::Approx(110.0));
    CHECK(tile.low[2] == doctest::Approx(0.0).scale(1.0));
    CHECK(tile.high[2] == doctest::Approx(7.0));
    CHECK(tile.centre[1] == doctest::Approx(105.0));
    CHECK(tile.reach == doctest::Approx(std::sqrt(6.0 * 6.0 + 5.0 * 5.0 + 3.5 * 3.5)));
    CHECK(made.model.nodes.size() == 2);
    CHECK(made.model.nodes[1].mesh == 1U);
    // Each mesh is there once, where it was made, and may throw shadows
    CHECK(made.model.nodes[1].local == lcd::Matrix{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1});
    CHECK(made.model.nodes[1].casts == std::vector{true});
    CHECK(made.model.roots == std::vector<std::size_t>{0, 1});
    CHECK(made.model.scenes.empty());
    CHECK_FALSE(made.model.shownScene.has_value());
    CHECK(made.model.copies.empty());
}

TEST_CASE("levels of the same trees share them, and what isn't in a tile is always there") {
    File file;
    const Json at{{"TRANSLATION", file.add({0, 0, 0, 9, 0, 0}, 3)}};
    file.node(0, at, level(1, 60, {}, false));
    file.node(1, at, level(0, 0, {}, true));
    // What one says of levels counts only in a tile
    file.node(0, at, {{"level", 1}, {"from", 9000}, {"shadow", true}});
    file.node(1, Json::object());
    // Not in the shown scene
    file.node(0, at, {{"tile", "b"}, {"level", 0}, {"from", 0}});
    file.json()["scenes"] = Json::array({Json{{"nodes", {0, 1, 2, 3}}}});
    const lcd::Scenery made = file.read();
    // Three times the same two, and one that stands alone
    CHECK(made.copies.size() == 3);
    REQUIRE(made.tiles.size() == 3);
    REQUIRE(made.tiles[0].levels.size() == 2);
    // The nearest level first, whatever the file's order
    CHECK(made.tiles[0].levels[0].groups == std::vector{lcd::Scenery::Group{1, 0, 2}});
    CHECK(made.tiles[0].levels[1].groups == std::vector{lcd::Scenery::Group{0, 0, 2}});
    CHECK(made.tiles[1].levels[0].groups == std::vector{lcd::Scenery::Group{0, 0, 2}});
    CHECK(made.tiles[2].levels[0].groups == std::vector{lcd::Scenery::Group{1, 2, 1}});
    CHECK(made.tiles[1].levels[0].from == 0.0);
    lcd::SceneryPicker picker;
    picker.pick(made.tiles, {5000.0F, 0.0F, 0.0F}, 1.0);
    CHECK(picker.shown() == std::vector<Shown>{{0, 1}, {1, 0}, {2, 0}});
    CHECK(picker.casting() == std::vector<Shown>{{1, 0}, {2, 0}});
}

TEST_CASE("a tile may be said by the node above, and leaves are drawn as leaves") {
    File file;
    file.node(0, {{"TRANSLATION", file.add({0, 0, 0}, 3)}});
    file.json()["nodes"].push_back({{"children", {0}}, {"extras", level(3, 70, 90, true, true)}});
    file.json()["nodes"].push_back({{"children", {1}}, {"extras", {{"replaces", {"Old_Trees", 5}}}}});
    file.json()["nodes"][1]["extras"]["replaces"] = {"Another"};
    const lcd::Scenery made = file.read();
    REQUIRE(made.tiles.size() == 1);
    CHECK(made.tiles[0].levels[0].from == 70.0);
    CHECK(made.tiles[0].end == 90.0);
    CHECK(made.blends());
    CHECK(made.replaces == std::vector<std::string>{"Old_Trees"});
    const lcd::Material& leaves = made.model.materials[0];
    CHECK(leaves.leaf);
    CHECK(leaves.coverage);
    CHECK(leaves.doubleSided);
    CHECK(leaves.leafEdges);
    CHECK(leaves.leafAlpha == 0.2);
    // Nothing here is made of it many times
    CHECK_FALSE(made.model.materials[1].doubleSided);

    lcd::Model circuit;
    for (const char* name : {"Road", "Old Trees", "Old_Trees"})
        circuit.nodes.emplace_back().name = name;
    lcd::hideReplaced(circuit, made);
    CHECK_FALSE(circuit.nodes[0].hidden);
    CHECK(circuit.nodes[1].hidden);
    CHECK_FALSE(circuit.nodes[2].hidden);
}

TEST_CASE("a tile's level goes by its nearest tree, and stays a little") {
    const lcd::Scenery made = threeLevels(false);
    lcd::SceneryPicker picker;
    CHECK_FALSE(made.blends());
    CHECK(levelsAt(picker, made, 0) == Levels{0});
    CHECK(picker.casting() == std::vector<Shown>{{0, 1}}); // shadowFrom
    CHECK(levelsAt(picker, made, 49) == Levels{0});
    CHECK(levelsAt(picker, made, 51) == Levels{1});
    CHECK(picker.casting() == std::vector<Shown>{{0, 1}});
    CHECK(levelsAt(picker, made, 47) == Levels{1});
    CHECK(levelsAt(picker, made, 45) == Levels{0});
    CHECK(levelsAt(picker, made, 47) == Levels{0});
    CHECK(levelsAt(picker, made, 201) == Levels{2});
    CHECK(picker.casting().empty());
    CHECK(levelsAt(picker, made, 401) == Levels{});
    CHECK(levelsAt(picker, made, 390) == Levels{});
    CHECK(levelsAt(picker, made, 367) == Levels{2});
    CHECK(levelsAt(picker, made, 401) == Levels{});
    CHECK(levelsAt(picker, made, 10) == Levels{0});
    // The way there, not only along the road: 30 m beside it and 40 m over it, then 1 m less
    lcd::SceneryPicker above;
    above.pick(made.tiles, {31.0F, 42.0F, 0.0F}, 1.0);
    CHECK(above.shown() == std::vector<Shown>{{0, 0}});
    above.pick(made.tiles, {31.0F, 43.1F, 0.0F}, 1.0);
    CHECK(above.shown() == std::vector<Shown>{{0, 1}});
    above.pick(made.tiles, {0.0F, 0.0F, 50.4F}, 1.0);
    CHECK(above.shown() == std::vector<Shown>{{0, 1}});
    above.pick(made.tiles, {0.0F, 0.0F, 45.0F}, 1.0);
    CHECK(above.shown() == std::vector<Shown>{{0, 0}});
    lcd::SceneryPicker further;
    CHECK(levelsAt(further, made, 60, 1.25) == Levels{0});
    lcd::SceneryPicker endless;
    CHECK(levelsAt(endless, threeLevels(false, false), 1e6F) == Levels{2});
}

TEST_CASE("the levels of a tile that blends are there together where they change") {
    CHECK(lcd::levelSpread(0) == 0.0);
    CHECK(lcd::levelSpread(10) == 5.0);
    CHECK(lcd::levelSpread(50) == 12.0);
    CHECK(lcd::levelSpread(200) == 32.0);
    const lcd::Scenery made = threeLevels(true);
    const std::vector<lcd::Scenery::Level>& levels = made.tiles[0].levels;
    CHECK(levels[0].range == std::array{-2.0F, -1.0F, 50.0F, 62.0F});
    CHECK(levels[1].range == std::array{38.0F, 50.0F, 200.0F, 232.0F});
    // None follows
    CHECK(levels[2].range == std::array{168.0F, 200.0F, 336.0F, 400.0F});
    CHECK(threeLevels(true, false).tiles[0].levels[2].range == std::array{168.0F, 200.0F, 1e8F, 2e8F});
    lcd::SceneryPicker picker;
    // The box is 2 m wide: its far side is that much further
    CHECK(levelsAt(picker, made, 30) == Levels{0});
    CHECK(levelsAt(picker, made, 37) == Levels{0, 1});
    CHECK(levelsAt(picker, made, 61) == Levels{0, 1});
    CHECK(levelsAt(picker, made, 63) == Levels{1});
    CHECK(levelsAt(picker, made, 63, 1.25) == Levels{0, 1});
    CHECK(levelsAt(picker, made, 180) == Levels{1, 2});
    CHECK(levelsAt(picker, made, 233) == Levels{2});
    // Whatever is drawn, one level casts, to past the shadows' reach
    CHECK(picker.casting() == std::vector<Shown>{{0, 1}});
    CHECK(levelsAt(picker, made, 349) == Levels{2});
    CHECK(picker.casting().size() == 1);
    CHECK(levelsAt(picker, made, 351) == Levels{2});
    CHECK(picker.casting().empty());
    CHECK(levelsAt(picker, made, 465) == Levels{});
}

TEST_CASE("fewer trees are drawn with plainer graphics, but one at least") {
    CHECK(lcd::drawnOf(10, 1.0) == 10);
    CHECK(lcd::drawnOf(10, 0.8) == 8);
    CHECK(lcd::drawnOf(5, 0.5) == 3);
    CHECK(lcd::drawnOf(10, 0.247) == 2);
    CHECK(lcd::drawnOf(10, 0.253) == 3);
    CHECK(lcd::drawnOf(5, 0.01) == 1);
    CHECK(lcd::drawnOf(1, 0.1) == 1);
    CHECK(lcd::drawnOf(0, 1.0) == 0);
}

TEST_CASE("a damaged scenery is refused") {
    const auto broken = [](const auto& change) {
        File file;
        Json at{{"TRANSLATION", file.add({0, 0, 0, 1, 0, 0}, 3)}, {"SCALE", file.add({1, 1, 1, 1, 1, 1}, 3)}};
        change(file, at);
        file.node(0, at, level(0, 0, {}, true));
        return file;
    };
    CHECK(broken([](File&, Json&) {}).read().copies.size() == 2);
    CHECK_THROWS_AS(broken([](File& f, Json& at) { at["SCALE"] = f.add({1, 1, 1}, 3); }).read(),
                    std::runtime_error);
    CHECK_THROWS_AS(broken([](File&, Json& at) { at["SCALE"] = 999; }).read(), std::runtime_error);
    CHECK_THROWS_AS(broken([](File& f, Json& at) { at = {{"_COLOR_0", f.add({1, 1, 1}, 3)}}; }).read(),
                    std::runtime_error);
    CHECK_THROWS_AS(File().read(), std::runtime_error);
    // Cars and circuits are drawn once: such a file isn't taken for one
    CHECK_THROWS_AS(lcd::parseModel(broken([](File&, Json&) {}).bytes()), std::runtime_error);
}

namespace {

Json placed(const char* set, int number, double from, std::optional<double> until = {}) {
    Json out{{"citySet", set}, {"level", number}, {"from", from}};
    if (until)
        out["until"] = *until;
    return out;
}

/// Two houses 1000 m apart, the second twice as large: seen whole up to 20 m, plainer up to 50, plainest up to 110.
/// The file has the levels in another order
File town() {
    File file;
    const Json at{{"TRANSLATION", file.add({0, 0, 0, 1000, 0, 0}, 3)}, {"SCALE", file.add({1, 1, 1, 2, 2, 2}, 3)}};
    file.node(1, at, placed("house", 1, 20));
    file.node(0, at, placed("house", 0, 0));
    file.node(1, at, placed("house", 2, 50, 110));
    // What throws the shadows, and what belongs to nothing
    file.node(0, Json::object(), {{"cityShadow", true}, {"cover", true}});
    file.json()["nodes"].push_back({{"children", {0, 1, 2, 3}}, {"extras", {{"city", true}}}});
    return file;
}

} // namespace

TEST_CASE("every placement in a city goes by its own distance") {
    const lcd::Scenery made = town().read();
    CHECK(made.city());
    CHECK_FALSE(made.blends());
    CHECK_FALSE(threeLevels(false).city());
    REQUIRE(made.tiles.size() == 3);
    // The shadow's tile comes first, then the houses in the file's order
    const lcd::Scenery::Tile& shadow = made.tiles[0];
    CHECK_FALSE(shadow.placed);
    CHECK(shadow.levels[0].groups.empty());
    CHECK(shadow.levels[1].groups == std::vector{lcd::Scenery::Group{0, 2, 1}});
    CHECK(shadow.low == std::array{-1.0F, 0.0F, 0.0F});
    CHECK(shadow.high == std::array{1.0F, 3.0F, 0.5F});
    CHECK(shadow.centre == std::array{0.0F, 1.5F, 0.25F});
    CHECK(shadow.reach == doctest::Approx(std::hypot(1.0F, 1.5F, 0.25F)));
    const lcd::Scenery::Tile& near = made.tiles[1];
    const lcd::Scenery::Tile& far = made.tiles[2];
    REQUIRE(near.levels.size() == 3);
    CHECK(near.placed);
    CHECK(near.end == 110.0);
    CHECK(near.levels[0].groups == std::vector{lcd::Scenery::Group{0, 0, 1}});
    CHECK(near.levels[1].groups == std::vector{lcd::Scenery::Group{1, 0, 1}});
    CHECK(far.levels[0].groups == std::vector{lcd::Scenery::Group{0, 1, 1}});
    CHECK(made.copies[1].rows[0][3] == 1000.0F);
    CHECK(near.levels[1].from == 20.0);
    CHECK(near.levels[1].until == 50.0);
    // Three.js's ball: round the middle of the box, as far as the farthest corner; (0, 3, 0.5) and (+-1, 0, 0)
    const float ball = std::hypot(1.0F, 1.5F, 0.25F);
    CHECK(near.centre[1] == doctest::Approx(1.5));
    CHECK(near.centre[2] == doctest::Approx(0.25));
    CHECK(near.reach == doctest::Approx(ball));
    CHECK(far.reach == doctest::Approx(2.0F * ball));
    CHECK(far.centre[0] == doctest::Approx(1000.0));
    CHECK(far.centre[1] == doctest::Approx(3.0));

    // From the near house's ball
    lcd::SceneryPicker picker;
    const auto at = [&](float away, double reach = 1.0) {
        picker.pick(made.tiles, {-away - ball, 1.5F, 0.25F}, reach);
        // Never seen itself
        CHECK(std::ranges::find(picker.shown(), Shown{0, 1}) == picker.shown().end());
        std::vector<Shown> houses;
        for (const Shown& shown : picker.shown())
            if (shown.tile != 0)
                houses.push_back(shown);
        return houses;
    };
    CHECK(at(0) == std::vector<Shown>{{1, 0}});
    CHECK(at(21) == std::vector<Shown>{{1, 0}}); // Stays 6 % past the change
    CHECK(at(21.5F) == std::vector<Shown>{{1, 1}});
    CHECK(at(19) == std::vector<Shown>{{1, 1}});
    CHECK(at(18.5F) == std::vector<Shown>{{1, 0}});
    CHECK(at(60) == std::vector<Shown>{{1, 2}});
    CHECK(at(116) == std::vector<Shown>{{1, 2}});
    CHECK(at(117) == std::vector<Shown>{});
    CHECK(at(111) == std::vector<Shown>{});
    CHECK(at(109) == std::vector<Shown>{{1, 2}});
    // Plainer graphics: all of it nearer
    CHECK(at(60, 0.5) == std::vector<Shown>{});
    CHECK(at(12, 0.5) == std::vector<Shown>{{1, 1}});
    // The houses throw none, their merged models do, from however far
    CHECK(picker.casting() == std::vector<Shown>{{0, 1}});
    at(1e6F);
    CHECK(picker.casting() == std::vector<Shown>{{0, 1}});
}

TEST_CASE("a model in several pieces has one ball round them all") {
    // Triangles of 1.82 m about their middles, their second piece moved or enlarged
    const auto ballOf = [](const std::vector<float>& place, const std::vector<float>& size) {
        File file;
        file.node(0, {{"TRANSLATION", file.add({0, 0, 0}, 3)}, {"SCALE", file.add({1, 1, 1}, 3)}}, placed("lamp", 0, 0));
        file.node(1, {{"TRANSLATION", file.add(place, 3)}, {"SCALE", file.add(size, 3)}}, placed("lamp", 0, 0));
        file.json()["nodes"][0]["extras"]["city"] = true;
        const lcd::Scenery made = file.read();
        REQUIRE(made.tiles.size() == 1);
        CHECK(made.tiles[0].levels[0].groups.size() == 2);
        return made.tiles[0];
    };
    const float one = std::hypot(1.0F, 1.5F, 0.25F);
    // Beside each other: as far as both reach
    const lcd::Scenery::Tile apart = ballOf({10, 0, 0}, {1, 1, 1});
    CHECK(apart.reach == doctest::Approx(5.0F + one));
    CHECK(apart.centre[0] == doctest::Approx(5.0));
    CHECK(apart.centre[1] == doctest::Approx(1.5));
    // One within the other, either way round
    const lcd::Scenery::Tile small = ballOf({0, 1.4F, 0.2F}, {0.1F, 0.1F, 0.1F});
    CHECK(small.reach == doctest::Approx(one));
    CHECK(small.centre[1] == doctest::Approx(1.5));
    const lcd::Scenery::Tile large = ballOf({0, -10, 0}, {10, 10, 10});
    CHECK(large.reach == doctest::Approx(10.0F * one));
    CHECK(large.centre[1] == doctest::Approx(5.0));
}

TEST_CASE("the mirrors show a city near by, a level plainer") {
    const lcd::Scenery made = town().read();
    lcd::Scenery::Tile house = made.tiles[1];
    const auto from = [&](double away) {
        return std::array<float, 3>{static_cast<float>(-away) - house.reach, 1.5F, 0.25F};
    };
    CHECK(house.reach < 2.2F);
    CHECK_FALSE(lcd::levelAside(house, 0, from(5)));
    house.reach = 2.3F;
    CHECK(lcd::levelAside(house, 0, from(5)) == 1);
    CHECK(lcd::levelAside(house, 2, from(100)) == 2);
    CHECK(lcd::levelAside(house, 2, from(169)) == 2);
    CHECK_FALSE(lcd::levelAside(house, 2, from(171)));
    // A forest's tile goes by its level alone
    lcd::Scenery wood = threeLevels(false);
    CHECK(lcd::levelAside(wood.tiles[0], 2, from(5000)) == 2);
    wood.tiles[0].levels[2].from = 360.0;
    CHECK_FALSE(lcd::levelAside(wood.tiles[0], 2, from(5)));
}

TEST_CASE("a city's cut-outs are leaves by their names, and its levels must match") {
    File file = town();
    file.json()["materials"][0]["name"] = "MI_MapleLeaf_A";
    CHECK(file.read().model.materials[0].leaf);
    file.json()["materials"][0]["name"] = "MI_Fence_08";
    const lcd::Scenery fence = file.read();
    CHECK(fence.model.materials[0].coverage);
    CHECK_FALSE(fence.model.materials[0].leaf);
    CHECK_FALSE(fence.model.materials[0].doubleSided);
    file.json()["materials"][0]["name"] = "MI_Bush01";
    CHECK(file.read().model.materials[0].leaf);
    // One house where the other levels have two
    File other = town();
    other.node(0, {{"TRANSLATION", other.add({0, 0, 0}, 3)}}, placed("house", 3, 80));
    CHECK_THROWS_AS(other.read(), std::runtime_error);
}
