// The headlamps of made-up cars against the web's own code on Three.js (tools/headlamps-reference.ts)
#include "content/headlamps.hpp"

#include "base64.hpp"
#include "core/quaternion.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace {

using namespace lcd;
using Json = nlohmann::json;

const std::filesystem::path kRepository = LCD_REPOSITORY;

const Json& headlampReference() {
    static const Json all = [] {
        std::ifstream in(kRepository / "native/tests/headlamps_reference.json");
        REQUIRE(in);
        return Json::parse(in);
    }();
    return all;
}

Vector3 vectorOf(const Json& from) {
    return {from[0].get<double>(), from[1].get<double>(), from[2].get<double>()};
}

/// The web writes its lamps' colours with 8 bits for each part
bool alike(double a, double b, double least = 1e-4) {
    return std::abs(a - b) <= std::max(least, 0.006 * std::max(std::abs(a), std::abs(b)));
}
/// @param colours the first and last of the numbers that are colours
bool alike(const std::vector<double>& mine, const Json& theirs, std::size_t first, std::size_t last) {
    double most = 0.0;
    for (std::size_t i = first; i <= last; i++)
        most = std::max(most, std::abs(mine[i]));
    for (std::size_t i = 0; i < mine.size(); i++) {
        const double other = theirs[i].get<double>();
        if (i >= first && i <= last ? !alike(mine[i], other, 0.006 * most) : std::abs(mine[i] - other) > 2e-5)
            return false;
    }
    return true;
}

std::vector<std::vector<double>> numbersOf(const std::vector<LampSpot>& spots) {
    std::vector<std::vector<double>> out;
    for (const LampSpot& s : spots)
        out.push_back({s.position.x, s.position.y, s.position.z, s.direction.x, s.direction.y, s.direction.z,
                       s.light[0], s.light[1], s.light[2], s.range, s.edge, s.whole});
    return out;
}

/// A car with parts of 0.2 m on its body, by their names and places
Model carWith(const std::vector<std::pair<std::string, Vector3>>& parts, const std::string& notes) {
    Model model;
    MeshPart part;
    part.vertices = {
        {{-0.1F, -0.1F, -0.1F}, {}, {}}, {{0.1F, 0.1F, 0.1F}, {}, {}}, {{0.0F, 0.1F, 0.0F}, {}, {}}};
    model.meshes.push_back({"lamp", {}, {part}});
    const Matrix still{1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0};
    model.nodes.resize(2 + parts.size());
    model.nodes[0].name = "CAR";
    model.nodes[0].extras = notes;
    model.nodes[0].children = {1};
    model.nodes[1].name = "BODY";
    model.nodes[1].parent = 0;
    for (Node& node : model.nodes)
        node.local = still;
    for (std::size_t i = 0; i < parts.size(); i++) {
        Node& node = model.nodes[2 + i];
        node.name = parts[i].first;
        node.parent = 1;
        node.mesh = 0;
        node.local[12] = parts[i].second.x;
        node.local[13] = parts[i].second.y;
        node.local[14] = parts[i].second.z;
        model.nodes[1].children.push_back(2 + i);
    }
    model.roots = {0};
    return model;
}

Headlamps headlampsOf(const Model& model, const std::string& classId = "road") {
    return {model, CarLamps(model), classId, 0.0, 0.0};
}

const Matrix kHere = placement({}, {});

} // namespace

TEST_CASE("headlamps are where the web has them, and shine as strongly") {
    std::map<std::string, std::size_t> compared;
    for (std::size_t number = 0; number < headlampReference()["cars"].size(); number++) {
        const Json& car = headlampReference()["cars"][number];
        CAPTURE(number);
        const Model model = parseModel(decoded(car["glb"].get<std::string>()));
        const double middle = car["middle"].get<double>();
        const Headlamps lamps(model, CarLamps(model, middle), car["classId"].get<std::string>(), middle,
                              car["drop"].get<double>());
        std::vector<std::size_t> covers = lamps.covers();
        std::ranges::sort(covers);
        CHECK(Json(covers) == car["covers"]);
        compared["covers"] += covers.size();
        for (std::size_t f = 0; f < car["frames"].size(); f++) {
            const Json& frame = car["frames"][f];
            CAPTURE(f);
            const Json& turn = frame["turn"];
            const Matrix chassis =
                placement(vectorOf(frame["position"]), {turn[0].get<double>(), turn[1].get<double>(),
                                                        turn[2].get<double>(), turn[3].get<double>()});
            const Matrix axes = multiply(chassis, placement({0.0, 0.0, car["forwards"].get<double>()}, {}));
            const bool on = frame["on"].get<bool>();
            const Headlamps::Beam beam = lamps.beam(on, frame["flash"].get<bool>());
            for (const bool twin : {true, false}) {
                const auto mine = numbersOf(lamps.spots(beam, axes, twin));
                const Json& theirs = frame[twin ? "two" : "one"];
                REQUIRE(mine.size() == theirs.size());
                for (std::size_t i = 0; i < mine.size(); i++) {
                    CAPTURE(i);
                    CAPTURE(Json(mine[i]).dump());
                    CAPTURE(theirs[i].dump());
                    CHECK(alike(mine[i], theirs[i], 6, 8));
                    compared["spots"]++;
                }
            }
            const std::vector<LampFlare> flares =
                lamps.flares(beam, on, frame["braking"].get<bool>(), axes, vectorOf(frame["eye"]),
                             frame["fromCar"].get<bool>());
            REQUIRE(flares.size() == frame["flares"].size());
            std::vector<bool> taken(flares.size(), false);
            for (const LampFlare& flare : flares) {
                const std::vector<double> mine{flare.position.x, flare.position.y, flare.position.z,
                                               flare.size,       flare.light[0],   flare.light[1],
                                               flare.light[2]};
                CAPTURE(Json(mine).dump());
                CAPTURE(frame["flares"].dump());
                bool found = false;
                for (std::size_t i = 0; i < taken.size() && !found; i++)
                    if (!taken[i] && alike(mine, frame["flares"][i], 4, 6))
                        found = taken[i] = true;
                CHECK(found);
                compared["flares"]++;
            }
            const std::vector<RoadLamp> mirrored = lamps.roadLamps(on, frame["braking"].get<bool>(), axes);
            REQUIRE(mirrored.size() == frame["wet"].size());
            for (std::size_t i = 0; i < mirrored.size(); i++) {
                const RoadLamp& lamp = mirrored[i];
                CHECK_FALSE(lamp.aim);
                CHECK(alike({lamp.at.x, lamp.at.y, lamp.at.z, lamp.light[0], lamp.light[1], lamp.light[2],
                             lamp.radius},
                            frame["wet"][i], 3, 5));
                compared["mirrored"]++;
            }
            const auto pool = lamps.roadBeam(beam, axes);
            REQUIRE(pool.has_value() == !frame["beam"].is_null());
            if (pool) {
                CHECK(alike({pool->at.x, pool->at.y, pool->at.z, pool->aim.x, pool->aim.y, pool->aim.z,
                             pool->strength, pool->range},
                            frame["beam"], 6, 6));
                compared["pools"]++;
            }
            std::map<std::pair<std::size_t, std::size_t>, std::array<double, 3>> glass;
            for (const PartGlow& glow : lamps.glass(beam, frame["lit"].get<bool>())) {
                CHECK(glow.through == PartGlow::Through::Emissive);
                CHECK(glass.insert({{glow.node, glow.part}, glow.light}).second);
            }
            CHECK(glass.size() == frame["glass"].size());
            for (const Json& part : frame["glass"]) {
                const auto lit = glass.find({part[0].get<std::size_t>(), part[1].get<std::size_t>()});
                CAPTURE(part.dump());
                REQUIRE(lit != glass.end());
                const std::vector<double> mine(lit->second.begin(), lit->second.end());
                CAPTURE(Json(mine).dump());
                CHECK(alike(mine, {part[2], part[3], part[4]}, 0, 2));
                compared["glass"]++;
            }
        }
    }
    CHECK(compared["covers"] > 30);
    CHECK(compared["spots"] > 800);
    CHECK(compared["flares"] > 500);
    CHECK(compared["glass"] > 2000);
    CHECK(compared["mirrored"] > 600);
    CHECK(compared["pools"] > 200);
}

TEST_CASE("the headlamps stand with the body") {
    const Model model = carWith(
        {{"HEADLIGHT_L", {0.6, 0.6, 1.9}}, {"HEADLIGHT_R", {-0.6, 0.6, 1.9}}},
        R"({"wheelCentres":{"WHEEL_LF":[0.8,0.3,1.5],"WHEEL_LR":[0.8,0.3,-1.5]},"extFx":{"version":1,"lights":[{"kind":"headlight","position":[0.6,0.6,1.9],"color":[1,1,1],"mirrorX":true}]}})");
    const auto heightOf = [&](const BodySeat& seat) {
        const auto spots =
            Headlamps(model, CarLamps(model), "road", 0.0, seat).spots(Headlamps::Beam::Low, kHere, true);
        REQUIRE(!spots.empty());
        return spots.front().position.y;
    };
    const double usual = heightOf({});
    CHECK(usual - heightOf(0.1) == doctest::Approx(0.1).epsilon(1e-6).scale(0.0));
    // 1.9 m ahead of what it turns about
    CHECK(heightOf({0.0, -0.02, 0.0}) - usual == doctest::Approx(-0.038).epsilon(5e-3).scale(0.0));
}

TEST_CASE("a mod's list of lamps can't put the headlamps into the cabin") {
    const std::string eye =
        R"("cameras":{"cockpit":{"pos":[0.35,1.05,-0.2]}},"wheelCentres":{"WHEEL_LF":[0.8,0.3,1.5],"WHEEL_LR":[0.8,0.3,-1.5]})";
    const auto entry = [](const std::string& node, const std::string& role, const std::string& source) {
        return R"({"nodes":[")" + node + R"("],"materials":[],"role":")" + role + R"(","source":")" + source +
               R"(","color":[0.2,0.1,0.05]})";
    };
    const std::vector<std::pair<std::string, Vector3>> parts{
        {"LEFT", {0.6, 0.6, 1.9}},  {"RIGHT", {-0.6, 0.6, 1.9}}, {"DASH", {0.3, 0.8, 0.8}},
        {"FOG", {0.2, 0.3, 2.0}},   {"STOP", {0.5, 0.7, -2.0}},  {"TRUNK", {0.0, 0.9, -1.9}},
        {"INNER", {0.0, 1.0, -0.2}}};
    const Model model = carWith(
        parts, "{" + eye + R"(,"extFx":{"version":1,"emissives":[)" + entry("DASH", "front", "headlights") +
                   "," + entry("FOG", "front", "fog_front") + "," + entry("LEFT", "front", "headlights") +
                   "," + entry("RIGHT", "front", "low_beam") + "," + entry("STOP", "brake", "brake") + "," +
                   entry("TRUNK", "rear", "extra_b") + "," + entry("INNER", "rear", "headlights") + "]}}");
    const Headlamps lamps = headlampsOf(model);
    const std::vector<LampSpot> spots = lamps.spots(Headlamps::Beam::Low, kHere, true);
    REQUIRE(spots.size() == 2);
    CHECK(spots[0].position.x == doctest::Approx(0.6));
    CHECK(spots[1].position.x == doctest::Approx(-0.6));
    CHECK(spots[0].position.z == doctest::Approx(2.0));
    CHECK(spots[0].position.y == doctest::Approx(0.6 + 0.52));
    // As bright as the class's, in the colour that the mod gives
    CHECK(spots[0].light[0] == doctest::Approx(270.0 * 2.6));
    CHECK(spots[0].light[1] == doctest::Approx(270.0 * 2.6 / 2.0));
    CHECK(lamps.flares(Headlamps::Beam::Low, true, false, kHere, {0.0, 1.0, 9.0}, false).size() == 2);
    const std::vector<LampFlare> behind =
        lamps.flares(Headlamps::Beam::Low, true, false, kHere, {0.0, 1.0, -9.0}, false);
    REQUIRE(behind.size() == 1);
    CHECK(behind[0].position.x == doctest::Approx(0.5));
}

TEST_CASE("a lamp that the converter left in the middle of the car is where the others are") {
    const Model model = carWith(
        {{"BULB", {0.5, 0.6, 1.8}}, {"BULB_R", {-0.5, 0.6, 1.8}}},
        R"({"extFx":{"version":1,"lights":[{"kind":"headlight","position":[0,0.57,0],"color":[1,1,1],"rangeM":45},)"
        R"({"kind":"brake","position":[0,0.57,0],"color":[1,1,1]}],"emissives":[{"nodes":["BULB","BULB_R"],)"
        R"("materials":[],"role":"front","source":"headlights","color":[200,150,110]}]}})");
    const Headlamps lamps = headlampsOf(model);
    const std::vector<LampSpot> spots = lamps.spots(Headlamps::Beam::Low, kHere, true);
    REQUIRE(spots.size() == 2);
    CHECK(spots[0].position.x == doctest::Approx(0.5));
    CHECK(spots[0].position.z == doctest::Approx(1.9));
    CHECK(spots[0].range == 220.0);
    // The tail's are the class's
    CHECK(lamps.flares(Headlamps::Beam::Dark, false, true, kHere, {0.0, 1.0, -9.0}, false).size() == 2);
}

TEST_CASE("a car with a lamp on one side and one in the middle has beams on both sides") {
    const Model model =
        carWith({{"LEFT", {0.6, 0.6, 1.8}}, {"MIDDLE", {0.03, 0.6, 1.8}}},
                R"({"extFx":{"version":1,"emissives":[{"nodes":["LEFT","MIDDLE"],"materials":[],)"
                R"("role":"front","source":"headlights","color":[1,1,1]}]}})");
    const std::vector<LampSpot> spots = headlampsOf(model).spots(Headlamps::Beam::Low, kHere, true);
    REQUIRE(spots.size() == 2);
    CHECK(spots[0].position.x == doctest::Approx(0.6));
    CHECK(spots[1].position.x == doctest::Approx(-0.6));
}

TEST_CASE("formula cars have no headlamps, only the light at the back") {
    const Headlamps lamps = headlampsOf(carWith({{"HEADLIGHT", {0.5, 0.6, 1.8}}}, "{}"), "f1");
    CHECK_FALSE(lamps.any());
    CHECK(lamps.beam(true, true) == Headlamps::Beam::Dark);
    CHECK(lamps.spots(lamps.beam(true, true), kHere, true).empty());
    CHECK(lamps.glass(Headlamps::Beam::Dark, true).empty());
    CHECK(lamps.flares(Headlamps::Beam::Dark, true, false, kHere, {0.0, 1.0, -9.0}, false).size() == 1);
    CHECK(Headlamps().spots(Headlamps::Beam::Dark, kHere, true).empty());
}

TEST_CASE("a wet road shows one lamp for each side, however many the car has there") {
    const Headlamps lamps = headlampsOf(carWith(
        {{"A", {0.5, 0.6, -2.0}}, {"B", {0.6, 0.6, -2.0}}, {"C", {0.7, 0.9, -2.0}}, {"D", {-0.6, 0.6, -2.0}}},
        R"({"extFx":{"version":1,"emissives":[{"nodes":["A","B","C","D"],"materials":[],)"
        R"("role":"rear","source":"headlights","color":[1,1,1]}]}})"));
    CHECK(lamps.roadLamps(false, false, kHere).empty());
    const std::vector<RoadLamp> shown = lamps.roadLamps(true, false, kHere);
    REQUIRE(shown.size() == 2);
    CHECK(shown[0].at.x == doctest::Approx(-0.6));
    CHECK(shown[0].light[0] == doctest::Approx(0.35));
    CHECK(shown[1].at.x == doctest::Approx(0.6));
    CHECK(shown[1].at.y == doctest::Approx(0.7));
    // Three of them count as two
    CHECK(shown[1].light[0] == doctest::Approx(0.7));
}
