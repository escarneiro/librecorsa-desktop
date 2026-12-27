#include "content/track_file.hpp"
#include "render/start_lamps_look.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

/// The start's lights at the circuit, worked out by hand from the web's scene-builder.ts

namespace {

using Pieces = std::vector<lcd::LinePiece>;

nlohmann::json padFile() {
    std::ifstream in(std::filesystem::path(LCD_REPOSITORY) / "test-content/tracks/test_pad/track_data.json");
    REQUIRE(in.is_open());
    return nlohmann::json::parse(in);
}

const lcd::Track& pad() {
    static const lcd::Track track(lcd::parseTrack(padFile().dump(), "pad"));
    return track;
}

/// Where a piece is beside the road at `s`: {along it, to its right, over it}
std::array<double, 3> placeOf(const lcd::LinePiece& piece, double s) {
    const lcd::TrackSample at = pad().sampleAt(s);
    lcd::Vector3 middle;
    for (const auto& corner : piece.corners)
        middle = middle + lcd::Vector3{corner[0], corner[1], corner[2]} * 0.25;
    const lcd::Vector3 from = middle - at.position;
    return {lcd::dot(from, at.tangent), lcd::dot(from, at.binormal), lcd::dot(from, at.normal)};
}

Pieces shown(const lcd::StartLamps& lamps, std::optional<int> red) {
    Pieces out;
    lamps.add(out, red);
    return out;
}

bool isRed(const lcd::LinePiece& piece) {
    return piece.colour[0] > 1.0F && piece.colour[1] < 0.1F && piece.colour[2] < 0.1F &&
           piece.colour[3] == 1.0F;
}
bool isGreen(const lcd::LinePiece& piece) {
    return piece.colour[1] > 1.0F && piece.colour[0] < 0.1F && piece.colour[2] < 0.5F;
}

/// A circuit of nodes with a triangle each, 0.2 m across, or with none
struct MadeUp {
    lcd::Model model;

    std::size_t node(const std::string& name, const lcd::Vector3& at,
                     std::vector<std::array<float, 3>> triangle = {{0.0F, 0.0F, 0.0F},
                                                                   {0.2F, 0.0F, 0.0F},
                                                                   {0.0F, 0.2F, 0.0F}},
                     std::optional<std::size_t> parent = {}) {
        lcd::Node& it = model.nodes.emplace_back();
        it.name = name;
        it.local = lcd::placement(at, lcd::Quaternion{});
        it.parent = parent;
        if (!triangle.empty()) {
            it.mesh = model.meshes.size();
            lcd::MeshPart& part = model.meshes.emplace_back().parts.emplace_back();
            for (const auto& corner : triangle) {
                part.indices.push_back(static_cast<std::uint32_t>(part.vertices.size()));
                part.vertices.push_back(
                    {.position = corner, .normal = {0.0F, 1.0F, 0.0F}, .uv = {0.0F, 0.0F}});
            }
        }
        const std::size_t index = model.nodes.size() - 1;
        if (parent)
            model.nodes[*parent].children.push_back(index);
        return index;
    }
};

double startOf(const lcd::Track& track) {
    const auto& grid = track.data().grid;
    return !grid.empty() && grid[0].s > 0.0 && grid[0].s < track.length() / 2.0 ? grid[0].s + 26.0 : 14.0;
}

} // namespace

TEST_CASE("five lamps of ours hang on the start's bridge: dark, red one by one, then green") {
    const lcd::StartLamps lamps(pad(), nullptr);
    CHECK_FALSE(lamps.own());
    const double s = startOf(pad());
    const Pieces dark = shown(lamps, 0);
    REQUIRE(dark.size() == 40);
    CHECK(std::none_of(dark.begin(), dark.end(), isRed));
    CHECK(std::none_of(dark.begin(), dark.end(), isGreen));
    for (std::size_t lamp = 0; lamp < 5; lamp++) {
        CAPTURE(lamp);
        double right = 0.0;
        for (std::size_t i = 0; i < 8; i++) {
            const auto [along, across, over] = placeOf(dark[lamp * 8 + i], s);
            right += across / 8.0;
            // Before their board, for the drivers
            CHECK(along == doctest::Approx(-0.41).epsilon(0.001));
            CHECK(std::abs(over - 5.75) < 0.17);
        }
        CHECK(right == doctest::Approx(2.2 + (static_cast<double>(lamp) - 2.0) * 0.59).epsilon(0.001));
    }
    // A disc of 0.17 m
    double widest = 0.0;
    for (std::size_t i = 0; i < 8; i++)
        for (const auto& corner : dark[i].corners) {
            lcd::LinePiece point{};
            point.corners = {corner, corner, corner, corner};
            const auto [along, across, over] = placeOf(point, s);
            CHECK(std::hypot(across - 1.02, over - 5.75) == doctest::Approx(0.17).epsilon(0.002));
            widest = std::max(widest, std::abs(across - 1.02));
        }
    CHECK(widest > 0.16);

    // sRGB's 0xff1a0a, 0x22c55e and 0x1a0505, brighter than the picture's white where lit
    const auto is = [](const lcd::LinePiece& piece, double r, double g, double b) {
        CHECK(piece.colour[0] == doctest::Approx(r).epsilon(0.001));
        CHECK(piece.colour[1] == doctest::Approx(g).epsilon(0.001));
        CHECK(piece.colour[2] == doctest::Approx(b).epsilon(0.001));
    };
    is(dark[0], 0.010330, 0.0015176, 0.0015176);
    is(shown(lamps, 1)[0], 3.2, 3.2 * 0.010330, 3.2 * 0.0030353);
    is(shown(lamps, std::nullopt)[0], 2.4 * 0.015996, 2.4 * 0.558340, 2.4 * 0.111932);

    const Pieces three = shown(lamps, 3);
    REQUIRE(three.size() == 40);
    for (std::size_t i = 0; i < three.size(); i++)
        CHECK(isRed(three[i]) == (i < 24));
    const Pieces green = shown(lamps, std::nullopt);
    REQUIRE(green.size() == 40);
    CHECK(std::all_of(green.begin(), green.end(), isGreen));
    // After what is there already
    Pieces both(2);
    lamps.add(both, 5);
    CHECK(both.size() == 42);
}

TEST_CASE("the start's lights are 26 m on from the first car's place, or 14 m on from the line") {
    nlohmann::json file = padFile();
    const auto along = [&](const nlohmann::json& of) {
        const lcd::Track track(lcd::parseTrack(of.dump(), "pad"));
        const Pieces pieces = shown(lcd::StartLamps(track, nullptr), 0);
        const auto& p = pieces[16].corners[0];
        return track.project(p[0], p[2]).sample.s + 0.41;
    };
    REQUIRE(file.contains("spawnGrid"));
    REQUIRE(!file["spawnGrid"].empty());
    file["spawnGrid"][0]["s"] = 100.0;
    CHECK(along(file) == doctest::Approx(126.0).epsilon(0.002));
    file["spawnGrid"][0]["s"] = pad().length() * 0.49;
    CHECK(along(file) == doctest::Approx(pad().length() * 0.49 + 26.0).epsilon(0.002));
    file["spawnGrid"][0]["s"] = pad().length() * 0.52;
    CHECK(along(file) == doctest::Approx(14.0).epsilon(0.01));
    file["spawnGrid"][0]["s"] = 0.0;
    CHECK(along(file) == doctest::Approx(14.0).epsilon(0.01));
}

TEST_CASE("a circuit's own lamps light up, by Assetto Corsa's names") {
    MadeUp circuit;
    const std::size_t gallery = circuit.node("gallery", {10.0, 5.0, 0.0}, {});
    // Two of the third lamp, and names that are none
    circuit.node("AC_SEMAPHORE_RED03", {1.0, 0.0, 0.0},
                 {{0.0F, 0.0F, 0.0F}, {0.2F, 0.0F, 0.0F}, {0.0F, 0.2F, 0.0F}}, gallery);
    circuit.node("KS_START_LIGHT_2", {2.0, 0.0, 0.0});
    circuit.node("ks_start_light_0", {3.0, 0.0, 0.0});
    circuit.node("AC_SEMAPHORE_RED5", {4.0, 0.0, 0.0});
    circuit.node("AC_SEMAPHORE_GREEN01", {5.0, 0.0, 0.0});
    for (const char* none :
         {"KS_START_LIGHT_5", "AC_SEMAPHORE_RED06", "AC_SEMAPHORE_RED00", "AC_SEMAPHORE_RED",
          "AC_SEMAPHORE_RED011", "KS_START_LIGHT_", "KS_START_LIGHT_01", "START_LIGHT_1"})
        circuit.node(none, {50.0, 0.0, 0.0});
    const lcd::StartLamps lamps(pad(), &circuit.model);
    CHECK(lamps.own());
    // Dark ones are the circuit's own look
    CHECK(shown(lamps, 0).empty());
    const auto xs = [&](std::optional<int> red) {
        std::vector<double> out;
        for (const lcd::LinePiece& piece : shown(lamps, red)) {
            CHECK((red ? isRed(piece) : isGreen(piece)));
            // A triangle, its last corner twice
            CHECK(piece.corners[2] == piece.corners[3]);
            out.push_back(std::round(piece.corners[0][0]));
        }
        std::sort(out.begin(), out.end());
        return out;
    };
    CHECK(xs(1) == std::vector{3.0});
    CHECK(xs(2) == std::vector{3.0});
    CHECK(xs(3) == std::vector{2.0, 3.0, 11.0});
    CHECK(xs(5) == std::vector{2.0, 3.0, 4.0, 11.0});
    CHECK(xs(std::nullopt) == std::vector{5.0});
    // A little before their glass
    const lcd::TrackSample at = pad().sampleAt(startOf(pad()));
    const auto corner = shown(lamps, 1)[0].corners[0];
    const lcd::Vector3 from = lcd::Vector3{corner[0], corner[1], corner[2]} - lcd::Vector3{3.0, 0.0, 0.0};
    CHECK(lcd::dot(from, at.tangent) == doctest::Approx(-0.02).epsilon(0.001));
}

TEST_CASE("ours hang on a circuit's gantry, and in the air only while a race waits") {
    MadeUp bare;
    bare.node("tree", {0.0, 0.0, 0.0});
    const lcd::StartLamps air(pad(), &bare.model);
    CHECK_FALSE(air.own());
    CHECK(shown(air, 2).size() == 40);
    CHECK(shown(air, std::nullopt).empty());

    // Boxes 5 m across the road, 1 m along it and 2 m high, by their two far corners
    const lcd::TrackSample at = pad().sampleAt(startOf(pad()));
    const auto gantry = [&](const std::string& name, double wide) {
        MadeUp circuit;
        const lcd::Vector3 reach = at.binormal * wide + at.tangent * 1.0 + lcd::Vector3{0.0, 2.0, 0.0};
        const std::vector<std::array<float, 3>> corners{
            {0.0F, 0.0F, 0.0F},
            {static_cast<float>(reach.x), static_cast<float>(reach.y), static_cast<float>(reach.z)},
            {0.0F, 0.0F, 0.0F}};
        const lcd::Vector3 from = at.position + lcd::Vector3{0.0, 4.0, 0.0};
        const std::size_t top = circuit.node(name, from, {});
        circuit.node("part", {0.0, 0.0, 0.0}, corners, top);
        circuit.node("AC_SEMAPHORE_RED01", {0.0, 0.0, 0.0});
        return circuit;
    };
    const auto across = [&](const lcd::StartLamps& lamps) {
        const Pieces pieces = shown(lamps, 5);
        REQUIRE(pieces.size() == 40);
        std::vector<double> out;
        for (std::size_t lamp = 0; lamp < 5; lamp++) {
            double right = 0.0;
            for (std::size_t i = 0; i < 8; i++)
                right += placeOf(pieces[lamp * 8 + i], startOf(pad()))[1] / 8.0;
            out.push_back(right);
        }
        return out;
    };
    const MadeUp wide = gantry("Prop_StartLights_0", 5.0);
    const lcd::StartLamps lamps(pad(), &wide.model);
    CHECK_FALSE(lamps.own());
    CHECK(shown(lamps, std::nullopt).size() == 40);
    const auto places = across(lamps);
    for (std::size_t i = 0; i < 5; i++)
        CHECK(places[i] == doctest::Approx(0.5 + static_cast<double>(i)).epsilon(0.01));
    const Pieces pieces = shown(lamps, 5);
    // Half its length and a bit before its middle, at the first row of red ones
    const auto low = placeOf(pieces[16 + 0], startOf(pad()));
    CHECK(low[0] == doctest::Approx(0.5 - 0.5 - 0.11).epsilon(0.01));
    double over = 0.0;
    for (std::size_t i = 0; i < 8; i++)
        over += placeOf(pieces[16 + i], startOf(pad()))[2] / 8.0;
    CHECK(over == doctest::Approx(4.75).epsilon(0.002));
    // A narrow one of the other name keeps them 0.28 m apart
    const MadeUp narrow = gantry("startlight_SUB1", 0.5);
    const auto close = across(lcd::StartLamps(pad(), &narrow.model));
    CHECK(close[1] - close[0] == doctest::Approx(0.28).epsilon(0.001));
    const MadeUp thin = gantry("Prop_StartLights_0", 0.5);
    const auto tight = across(lcd::StartLamps(pad(), &thin.model));
    CHECK(tight[1] - tight[0] == doctest::Approx(0.1).epsilon(0.001));
}
