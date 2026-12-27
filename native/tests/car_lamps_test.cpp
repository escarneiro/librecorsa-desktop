// The lamps of converted cars, against the web's own lamp code on Three.js (tools/lamps-reference.ts)
#include "content/car_lamps.hpp"

#include "base64.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <array>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <utility>

namespace {

using namespace lcd;
using Json = nlohmann::json;

const std::filesystem::path kRepository = LCD_REPOSITORY;

const Json& reference() {
    static const Json all = [] {
        // Or cars of one's own, checked locally (the tool's MODELS)
        const char* other = std::getenv("LCD_LAMPS_REFERENCE");
        std::ifstream in(other ? std::filesystem::path(other) : kRepository / "native/tests/car_lamps_reference.json");
        REQUIRE(in);
        return Json::parse(in);
    }();
    return all;
}

Model modelOf(const Json& car) {
    if (car.contains("file"))
        return loadModel(kRepository / car["file"].get<std::string>());
    return parseModel(decoded(car["glb"].get<std::string>()));
}

CarReadings readingsOf(const Json& from) {
    CarReadings out;
    out.throttle = from["throttle"].get<double>();
    out.brake = from["brake"].get<double>();
    out.steering = from["steering"].get<double>();
    out.gear = from["gear"].get<int>();
    out.rpm = from["rpm"].get<double>();
    out.speedKmh = from["speedKmh"].get<double>();
    out.boostBar = from["turboBoostBar"].get<double>();
    out.fuel = from["fuelKg"].get<double>();
    out.stalled = from["engineStalled"].get<bool>();
    // The other wheels' are at most 0
    out.mostSlip = std::max(0.0, from["slip"].get<double>());
    return out;
}

CarSurroundings aroundOf(const Json& from) {
    CarSurroundings out;
    out.headlights = from["headlights"].get<bool>();
    out.highBeam = from["highBeam"].get<bool>();
    out.turnLeft = from["turnLeft"].get<bool>();
    out.turnRight = from["turnRight"].get<bool>();
    out.hazard = from["hazard"].get<bool>();
    out.pitLimiter = from["pitLimiter"].get<bool>();
    out.flag = static_cast<CarSurroundings::Flag>(from["flag"].get<int>());
    out.place = from["place"].get<std::size_t>();
    out.rain = from["rain"].get<double>();
    out.sunElevationDeg = from["sun"].get<double>();
    out.switches = from["switches"].get<std::array<bool, 8>>();
    return out;
}

/// What a part shows: its light, and whether through no texture (0), its emissive one (1) or its colour (2)
struct Shown {
    std::array<double, 3> light{};
    int through = 0;
    bool operator==(const Shown&) const = default;
};

/// A car with one lamp on its body
/// @param front where the lamp's front is
Model withLamp(const std::string& name, float front, const std::string& notes) {
    Model model;
    MeshPart part;
    part.vertices = {{{0.0F, 1.0F, front}, {}, {}}, {{0.1F, 1.0F, front - 0.1F}, {}, {}}, {{0.0F, 1.1F, front}, {}, {}}};
    model.meshes.push_back({"lamp", {}, {part}});
    model.nodes.resize(3);
    for (Node& node : model.nodes)
        node.local = {1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0};
    model.nodes[0].name = "CAR";
    model.nodes[0].children = {1};
    model.nodes[0].extras = notes;
    model.nodes[1].name = "BODY";
    model.nodes[1].parent = 0;
    model.nodes[1].children = {2};
    model.nodes[2].name = name;
    model.nodes[2].parent = 1;
    model.nodes[2].mesh = 0;
    model.roots = {0};
    return model;
}

} // namespace

TEST_CASE("the lamps shine as the web's do") {
    std::size_t lamps = 0;
    std::size_t dark = 0;
    std::size_t wrong = 0;
    std::size_t flares = 0;
    std::string first;
    for (const Json& car : reference()["cars"]) {
        const std::size_t number = static_cast<std::size_t>(&car - &reference()["cars"][0]);
        const Model model = modelOf(car);
        const CarLamps own(model, car["middle"].get<double>());
        CarLamps::Memory memory;
        for (const Json& frame : car["frames"]) {
            std::map<std::pair<std::size_t, std::size_t>, Shown> shown;
            const double seconds = frame["seconds"].get<double>();
            for (const PartGlow& glow :
                 own.glow(memory, readingsOf(frame["car"]), aroundOf(frame["around"]), seconds)) {
                const auto& material = model.meshes[*model.nodes[glow.node].mesh].parts[glow.part].material;
                const bool pictured = material && model.materials[*material].emissiveTexture;
                const bool fresh =
                    shown.insert({{glow.node, glow.part}, {glow.light, glow.through == PartGlow::Through::Colour ? 2 : pictured ? 1 : 0}}).second;
                CHECK(fresh);
            }
            std::size_t found = 0;
            for (const Json& part : frame["parts"]) {
                const std::pair at{part[0].get<std::size_t>(), part[1].get<std::size_t>()};
                Shown expected{{part[2].get<double>(), part[3].get<double>(), part[4].get<double>()}, part[5].get<int>()};
                const auto lamp = shown.find(at);
                Shown here;
                if (lamp != shown.end()) {
                    here = lamp->second;
                    found++;
                } else if (const auto& m = model.meshes[*model.nodes[at.first].mesh].parts[at.second].material) {
                    // Its material's own
                    here = {model.materials[*m].emissive, model.materials[*m].emissiveTexture ? 1 : 0};
                }
                const bool lit = expected.light != std::array{0.0, 0.0, 0.0};
                (lit ? lamps : dark)++;
                // Without light it doesn't matter what it shines through
                if (!lit)
                    here.through = expected.through;
                if (here != expected && wrong++ == 0)
                    first = "car " + std::to_string(number) + ", frame " +
                            std::to_string(&frame - &car["frames"][0]) + ", " + part.dump() + " here " +
                            Json(here.light).dump() + " through " + std::to_string(here.through) +
                            (lamp == shown.end() ? ", its own" : "");
            }
            const std::vector<LampFlare> glare = own.flares(
                memory, readingsOf(frame["car"]), aroundOf(frame["around"]), placement({}, {}), seconds);
            // None on the title screen, where the lamps are only lit
            if (!frame["around"]["lit"].get<bool>()) {
                REQUIRE(glare.size() == frame["flares"].size());
                for (std::size_t i = 0; i < glare.size(); i++) {
                    const LampFlare& f = glare[i];
                    const std::array mine{f.position.x, f.position.y, f.position.z, f.size,
                                          f.light[0],   f.light[1],   f.light[2]};
                    CAPTURE(frame["flares"][i].dump());
                    for (std::size_t c = 0; c < mine.size(); c++)
                        CHECK(mine[c] == doctest::Approx(frame["flares"][i][c].get<double>()).epsilon(1e-9));
                    flares++;
                }
            }
            // None that the web has not
            if (found != shown.size() && wrong++ == 0)
                first = "car " + std::to_string(number) + " has lamps the web leaves alone";
        }
    }
    MESSAGE(lamps << " lit, " << dark << " dark");
    CAPTURE(first);
    CHECK(lamps > 100);
    CHECK((!reference()["cars"][0].contains("glb") || flares > 300));
    CHECK(wrong == 0);
}

TEST_CASE("a broken list of lamps breaks nothing") {
    const char* const kLists[] = {
        R"({"version": 1, "emissives": 3})",
        R"({"version": 1, "emissives": [3, null, {}, {"source": 5, "nodes": "BODY", "color": [1, 1, 1]}]})",
        R"({"version": 1, "emissives": [{"source": "always", "nodes": ["LAMP", 7]}]})",
        R"({"version": 1, "emissives": [{"source": "always", "nodes": ["LAMP"], "color": [1, "a", 3]}]})",
        R"({"version": 1, "adaptiveEmissive": 4, "refractingHeadlights": {"a": 1}})",
        R"({"version": 1, "ledPanels": [{"nodes": ["LAMP"]}, {"nodes": ["LAMP"], "color": 3}, 4], "lights": [2, {"kind": "extra"}]})",
        R"([1, 2])",
    };
    for (const char* list : kLists) {
        CAPTURE(list);
        const CarLamps lamps(withLamp("LAMP", 0.0, std::string(R"({"cameras": 3, "wheelCentres": [], "extFx": )") + list + "}"));
        CarLamps::Memory memory;
        CHECK(lamps.glow(memory, {}, {}, 0.02).empty());
    }
}

TEST_CASE("the tail begins half a metre behind the centre of gravity") {
    CarReadings braking;
    braking.brake = 1.0;
    const auto shines = [&](float front, double middle) {
        const CarLamps lamps(withLamp("REAR_LIGHT", front, "{}"), middle);
        CarLamps::Memory memory;
        CHECK(lamps.glow(memory, {}, {}, 0.02).empty());
        return !lamps.glow(memory, braking, {}, 0.02).empty();
    };
    CHECK(shines(-0.52F, 0.0));
    CHECK(!shines(-0.48F, 0.0));
    CHECK(shines(-0.62F, 0.1));
    CHECK(!shines(-0.58F, 0.1));
}

TEST_CASE("a dash's lamps are dimmed by the headlights where the mod asks for it") {
    const auto light = [](const std::string& source) {
        const CarLamps lamps(withLamp(
            "LAMP", 0.0F,
            R"({"extFx": {"version": 1, "adaptiveEmissive": {"intensity": 1, "headlightsDimming": 0.3}, "emissives": [{"nodes": ["LAMP"], "color": [2, 1, 0], "source": ")" +
                source + "\"}]}}"));
        CarLamps::Memory memory;
        CarSurroundings around;
        around.headlights = true;
        const std::vector<PartGlow> glow = lamps.glow(memory, {}, around, 0.02);
        REQUIRE(glow.size() == 1);
        return glow.front().light[0];
    };
    CHECK(light("dash") == doctest::Approx(1.4));
    CHECK(light("interior") == doctest::Approx(1.4));
    CHECK(light("headlights") == 2.0);
}

TEST_CASE("a lamp that the converter left in the middle of the car, or in the cabin, has no glare") {
    const auto glare = [](const std::string& kind, const std::string& at, double eye = 1.0) {
        const CarLamps lamps(withLamp(
            "LAMP", 0.0F,
            R"({"cameras": {"cockpit": {"pos": [0.35, )" + std::to_string(eye) +
                R"(, -0.2]}}, "extFx": {"version": 1, "lights": [{"id": "x", "source": "always", "color": [1, 1, 1], "kind": ")" +
                kind + R"(", "position": )" + at + "}]}}"));
        CarLamps::Memory memory;
        return lamps.flares(memory, {}, {}, placement({0.0, 0.0, 100.0}, {}), 0.02);
    };
    CHECK(glare("flame", "[-0.0016, 0.6158, 0.0]").empty());
    // As far under the driver as it may be
    CHECK(glare("flame", "[-0.0016, 0.6158, 0.0]", 9.0).empty());
    CHECK(glare("extra", "[0.46, 0.38, 0.29]").empty());
    CHECK(glare("headlight", "[0.6, 0.6, 2]").empty());
    CHECK(glare("nonsense", "[0.6, 0.6, 2]").empty());
    CHECK(glare("extra", "[0.6, 0.6]").empty());
    const std::vector<LampFlare> one = glare("extra", "[0.6, 0.6, 2]");
    REQUIRE(one.size() == 1);
    CHECK(one[0].position.z == doctest::Approx(102.0));
    CHECK(one[0].size == 0.18);
    CHECK(one[0].light[1] == doctest::Approx(0.78));
}
