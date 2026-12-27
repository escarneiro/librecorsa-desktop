// The instruments of converted cars, against the web's own code on Three.js (tools/instruments-reference.ts)
#include "content/car_dash.hpp"

#include "base64.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cmath>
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
        const char* other = std::getenv("LCD_DASH_REFERENCE");
        std::ifstream in(other ? std::filesystem::path(other) : kRepository / "native/tests/car_dash_reference.json");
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

std::optional<double> maybe(const Json& value) {
    return value.is_null() ? std::nullopt : std::optional(value.get<double>());
}

DashReadings readingsOf(const Json& from) {
    DashReadings out;
    out.car.throttle = from["throttle"].get<double>();
    out.car.brake = from["brake"].get<double>();
    out.car.gear = from["gear"].get<int>();
    out.car.rpm = from["rpm"].get<double>();
    out.car.speedKmh = from["speedKmh"].get<double>();
    out.car.boostBar = from["turboBoostBar"].get<double>();
    out.car.fuel = from["fuelKg"].get<double>();
    out.car.stalled = from["engineStalled"].get<bool>();
    out.car.mostSlip = 0.0;
    out.lap = from["lapCount"].get<int>();
    out.lapMs = from["currentLapTimeMs"].get<double>();
    out.bestMs = maybe(from["bestLapTimeMs"]);
    out.lastMs = maybe(from["lastLapTimeMs"]);
    out.deltaMs = maybe(from["deltaMs"]);
    if (const auto level = maybe(from["tcLevel"]))
        out.tractionControl = static_cast<int>(*level);
    out.tyres = from["tireTempsC"].get<std::array<double, 4>>();
    if (!from["tireOptimalTempC"].is_null())
        out.tyreWindow = from["tireOptimalTempC"].get<std::array<double, 2>>();
    return out;
}

CarSurroundings aroundOf(const Json& from) {
    CarSurroundings out;
    out.headlights = from["headlights"].get<bool>();
    out.turnLeft = from["turnLeft"].get<bool>();
    out.sunElevationDeg = from["sun"].get<double>();
    out.switches = from["switches"].get<std::array<bool, 8>>();
    return out;
}

/// A page as the tool's canvas notes it
Json noted(const Page& page) {
    Json out = Json::array();
    for (const Stroke& s : page) {
        const Json colour{s.colour[0], s.colour[1], s.colour[2]};
        if (s.words.empty()) {
            out.push_back({s.box[0], s.box[1], s.box[2], s.box[3], colour});
            continue;
        }
        const char* const align = s.align == Stroke::Align::Left ? "left" : s.align == Stroke::Align::Right ? "right" : "center";
        out.push_back({s.box[0], s.box[1], s.words,
                       (s.light ? "" : "bold ") + std::to_string(s.size) + "px Arial, Helvetica, sans-serif", align,
                       s.byMiddle ? "middle" : "alphabetic", s.narrow, s.widest / s.narrow, colour});
    }
    return out;
}

/// The same but for the last bits of its numbers
bool alike(const Json& a, const Json& b, double tolerance) {
    if (a.is_number() && b.is_number())
        return std::abs(a.get<double>() - b.get<double>()) <= tolerance;
    if (!a.is_array() || !b.is_array())
        return a == b;
    return a.size() == b.size() &&
           std::ranges::equal(a, b, [&](const Json& x, const Json& y) { return alike(x, y, tolerance); });
}

struct Wrong {
    std::size_t count = 0;
    std::string first;
    void check(bool right, const std::string& what) {
        if (!right && count++ == 0)
            first = what;
    }
};

Matrix still() {
    return {1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0};
}

/// A car with a needle and a dial of one picture on its body
Model dashOf(const std::string& notes) {
    Model model;
    model.images.push_back({100, 50, std::vector<std::uint8_t>(20000, 9)});
    model.textures.push_back({});
    Material material;
    material.baseColorTexture = 0;
    model.materials.push_back(material);
    MeshPart part;
    part.vertices = {{{0.0F, 1.0F, 0.0F}, {}, {}}, {{0.1F, 1.0F, 0.0F}, {}, {}}, {{0.0F, 1.1F, 0.0F}, {}, {}}};
    part.indices = {0, 1, 2};
    part.material = 0;
    model.meshes.push_back({"dial", {}, {part}});
    const std::array<const char*, 5> names{"CAR", "BODY", "DIAL", "NEEDLE", "OTHER"};
    for (std::size_t i = 0; i < names.size(); i++) {
        Node node;
        node.name = names[i];
        node.local = still();
        if (i > 0)
            node.parent = i == 1 ? 0 : 1;
        if (i == 2 || i == 4)
            node.mesh = 0;
        model.nodes.push_back(node);
    }
    model.nodes[0].children = {1};
    model.nodes[0].extras = notes;
    model.nodes[1].children = {2, 3, 4};
    model.roots = {0};
    return model;
}

/// Degrees about Z
double turnOf(const Matrix& m) {
    return std::atan2(m[1], m[0]) * 180.0 / 3.141592653589793;
}

} // namespace

TEST_CASE("a car's instruments show what the web's do") {
    Wrong wrong;
    std::size_t needles = 0, lights = 0, pages = 0, wheels = 0, fitted = 0;
    for (const Json& car : reference()["cars"]) {
        const std::string number = "car " + std::to_string(&car - &reference()["cars"][0]) + ": ";
        Model model = modelOf(car);
        const std::size_t nodes = model.nodes.size();
        const std::vector<Material> materials = model.materials;
        const CarDash dash(model, car["revLights"].get<std::array<double, 2>>());
        // What a part of the model shows, of what it had
        const auto pieceOf = [&](std::size_t node, std::size_t part) -> const MeshPart& {
            return model.meshes[*model.nodes[node].mesh].parts[part];
        };

        const std::vector<Matrix> world = model.worldMatrices();
        wrong.check(model.nodes.size() - nodes == car["texts"].size(), number + "other texts");
        if (wrong.count > 0)
            break;
        std::vector<std::size_t> textures;
        for (std::size_t i = 0; i < car["texts"].size(); i++) {
            const Json& text = car["texts"][i];
            const MeshPart& part = pieceOf(nodes + i, 0);
            const Material& material = model.materials[*part.material];
            const Image& picture = model.images[model.textures[*material.baseColorTexture].image];
            textures.push_back(*material.baseColorTexture);
            Json corners = Json::array();
            for (const Vertex& v : part.vertices) {
                const Vector3 at = transformed({v.position[0], v.position[1], v.position[2]}, world[nodes + i]);
                corners.push_back({at.x, at.y, at.z});
            }
            wrong.check(alike(corners, text["corners"], 1e-6),
                        number + "text " + std::to_string(i) + " at " + corners.dump() + ", there " + text["corners"].dump());
            wrong.check(material.baseColor[3] == text["opacity"].get<double>(), number + "opacity");
            wrong.check(Json{picture.width, picture.height} == text["size"], number + "size " + text["size"].dump());
            fitted++;
        }
        std::optional<std::size_t> screen;
        if (const Json& there = car["screen"]; !there.is_null()) {
            const MeshPart& part = pieceOf(there["node"].get<std::size_t>(), there["part"].get<std::size_t>());
            screen = model.materials[*part.material].emissiveTexture;
            Json uv = Json::array();
            for (const std::uint32_t i : part.indices) {
                uv.push_back(part.vertices[i].uv[0]);
                // From the bottom in Three.js
                uv.push_back(1.0 - part.vertices[i].uv[1]);
            }
            wrong.check(alike(uv, there["uv"], 1e-6), number + "the screen's picture lies " + uv.dump());
            for (const Json& hidden : there["hidden"])
                wrong.check(pieceOf(hidden[0].get<std::size_t>(), hidden[1].get<std::size_t>()).indices.empty(), number + "not hidden");
            wheels++;
        }

        CarDash::Memory memory;
        std::map<std::size_t, Json> shown;
        std::map<std::size_t, Json> expected;
        for (const Json& frame : car["frames"]) {
            const std::string when = number + "frame " + std::to_string(&frame - &car["frames"][0]) + ": ";
            const CarDash::Frame now =
                dash.update(memory, readingsOf(frame["car"]), aroundOf(frame["around"]), frame["seconds"].get<double>());

            std::map<std::size_t, Matrix> turned;
            for (const CarDriver::Posed& needle : now.needles)
                turned[needle.node] = needle.local;
            for (const Json& needle : frame["needles"]) {
                const std::size_t node = needle[0].get<std::size_t>();
                Matrix there{};
                std::copy(needle.begin() + 1, needle.end(), there.begin());
                const auto here = turned.find(node);
                const bool curved = std::ranges::find(car["curved"], Json(model.nodes[node].name)) != car["curved"].end();
                wrong.check(here != turned.end() && (curved || alike(Json(here->second), Json(there), 1e-9)), when + "needle " + model.nodes[node].name);
                turned.erase(node);
                needles++;
            }
            for (const auto& [node, local] : turned)
                wrong.check(alike(Json(local), Json(model.nodes[node].local), 1e-9), when + "a needle the web leaves alone");

            std::map<std::pair<std::size_t, std::size_t>, PartGlow> glow;
            for (const PartGlow& one : now.glow)
                glow[{one.node, one.part}] = one;
            for (const Json& light : frame["lights"]) {
                const std::pair at{light[0].get<std::size_t>(), light[1].get<std::size_t>()};
                const auto here = glow.find(at);
                const std::array there{light[2].get<double>(), light[3].get<double>(), light[4].get<double>()};
                const bool lit = there != std::array{0.0, 0.0, 0.0};
                const std::optional<std::size_t>& material = pieceOf(at.first, at.second).material;
                const bool pictured = here != glow.end() && here->second.through == PartGlow::Through::Emissive && material &&
                                      model.materials[*material].emissiveTexture;
                wrong.check(here != glow.end() && alike(Json(here->second.light), Json(there), 1e-12) &&
                                (!lit || pictured == (light[5].get<int>() == 1)),
                            when + "light " + light.dump() + ", here " +
                                (here == glow.end() ? "none" : Json(here->second.light).dump() + (pictured ? " pictured" : "")));
                glow.erase(at);
                lights++;
            }
            for (std::size_t i = 0; i < textures.size(); i++) {
                const auto here = glow.find({nodes + i, 0});
                wrong.check(here != glow.end() && here->second.through == PartGlow::Through::Unlit &&
                                alike(Json(here->second.light), frame["colours"][i], 1e-12),
                            when + "colour of text " + std::to_string(i));
                glow.erase({nodes + i, 0});
            }
            wrong.check(glow.empty(), when + "lights the web leaves alone");

            for (const CarDash::Change& change : now.screens)
                shown[change.texture] = noted(change.page);
            const auto compare = [&](std::size_t texture, const Json& page, const std::string& what) {
                if (!page.is_null()) {
                    expected[texture] = page;
                    pages++;
                }
                const Json& here = shown[texture];
                const Json& there = expected[texture];
                const bool blank = (here.is_null() || here.empty()) && (there.is_null() || there.empty());
                wrong.check(blank || alike(here, there, 1e-9), when + what + " shows " + here.dump() + ", there " + there.dump());
            };
            for (std::size_t i = 0; i < textures.size(); i++)
                compare(textures[i], frame["pages"][i], "text " + std::to_string(i));
            if (screen)
                compare(*screen, frame["wheel"], "the wheel");
        }
    }
    MESSAGE(needles << " needles, " << lights << " lights, " << pages << " pages, " << fitted << " texts, " << wheels << " wheels");
    CHECK(wrong.count == 0);
    CHECK_MESSAGE(wrong.first.empty(), wrong.first.substr(0, 1500));
    CHECK(pages > 100);
}

TEST_CASE("an odometer counts as the web's") {
    for (const Json& one : reference()["odometer"]) {
        CAPTURE(one.dump());
        Odometer odometer;
        odometer.digits = one["digits"].get<int>();
        odometer.miles = one["units"] == "mi";
        CHECK(odometer.saying(one["km"].get<double>()) == one["text"].get<std::string>());
    }
    // A trip's last figure is the tenths, and it never runs ahead
    Odometer trip;
    trip.trip = true;
    trip.digits = 4;
    CHECK(trip.saying(12.39) == "0123");
    CHECK(trip.saying(1000.0) == "0000");
    CHECK(trip.saying(-1.0) == "0000");
}

TEST_CASE("an odometer's figures go into its window on the dial, and no other part's picture changes") {
    Model model = dashOf(R"({"wheelCentres": {}, "extFx": {"version": 1, "odometers": [
        {"kind": "main", "node": "DIAL", "window": [0.1, 0.2, 0.6, 0.4], "digits": 6, "color": [1, 1, 1], "background": [0, 0, 0]},
        {"kind": "trip", "node": "DIAL", "window": [0.1, 0.8, 0.4, 0.1], "digits": 4, "lastColor": [255, 0, 0], "lastBackground": [1, 1, 1]},
        {"kind": "main", "node": "OTHER", "window": [0.1, 0.2, 7, 0.4]}, {"kind": "main", "node": "NOWHERE", "window": [0, 0, 1, 1]}, 3]}})");
    const CarDash dash(model, {1.0, 2.0});
    CHECK(*model.meshes[*model.nodes[4].mesh].parts[0].material == 0);
    CHECK(*model.materials[0].baseColorTexture == 0);
    const Material& dial = model.materials[*model.meshes[*model.nodes[2].mesh].parts[0].material];
    CarDash::Memory memory;
    DashReadings now;
    now.car.speedKmh = 360.0;
    // 0.15 km
    const CarDash::Frame first = dash.update(memory, now, {}, 1.5);
    REQUIRE(first.screens.size() == 1);
    const CarDash::Change& change = first.screens[0];
    CHECK(change.texture == *dial.baseColorTexture);
    CHECK(change.width == 100);
    CHECK(change.height == 50);
    REQUIRE(change.over != nullptr);
    CHECK(change.over->pixels.size() == 20000);
    // The window, six figures; the window, three, the last one's own ground and it
    REQUIRE(change.page.size() == 13);
    CHECK(change.page[0].box == std::array{10.0, 10.0, 60.0, 20.0});
    CHECK(change.page[1].box[0] == doctest::Approx(15.0));
    CHECK(change.page[6].box[0] == doctest::Approx(65.0));
    // Bold figures of 0.556 of their size across, in windows 10 wide and 20 high
    CHECK(change.page[1].size == 17);
    CHECK(change.page[1].box[1] == doctest::Approx(20.0 + 17 * 0.716 / 2.0));
    CHECK(change.page[1].align == Stroke::Align::Centre);
    CHECK(change.page[6].words == "0");
    CHECK(change.page[11].box == std::array{40.0, 40.0, 10.0, 5.0});
    CHECK(change.page[10].colour == ScreenColour{255, 255, 255});
    CHECK(change.page[11].colour == ScreenColour{255, 255, 255});
    CHECK(change.page[12].colour == ScreenColour{255, 0, 0});
    CHECK(change.page[12].words == "1");
    CHECK(change.page[12].size == 6);
    // Nothing new to show for 100 m; not while time stands still either
    CHECK(dash.update(memory, now, {}, 0.4).screens.empty());
    CHECK(dash.update(memory, now, {}, 0.0).screens.empty());
    CHECK(dash.update(memory, now, {}, 0.2).screens.size() == 1);
}

TEST_CASE("a needle follows its dial's curve") {
    const auto at = [](const std::string& needle, const CarReadings& car) {
        Model model = dashOf(R"({"wheelCentres": {}, "extFx": {"version": 1, "instruments": {"needles": [)" + needle + "]}}}");
        const CarDash dash(model, {1.0, 2.0});
        CarDash::Memory memory;
        DashReadings now;
        now.car = car;
        const CarDash::Frame frame = dash.update(memory, now, {}, 0.02);
        REQUIRE(frame.needles.size() == 1);
        CHECK(frame.needles[0].node == 3);
        return turnOf(frame.needles[0].local);
    };
    const std::string speed = R"({"kind": "speed", "node": "NEEDLE", "axis": [0, 0, 1], "minValue": 0, "maxValue": 200, "minAngleDeg": 0, "maxAngleDeg": 90,
        "curve": [[0, 0], [100, 80], [90, 7], [200, 90]]})";
    CarReadings car;
    CHECK(at(speed, car) == doctest::Approx(0.0));
    car.speedKmh = 50.0;
    CHECK(at(speed, car) == doctest::Approx(40.0));
    car.speedKmh = 100.0;
    CHECK(at(speed, car) == doctest::Approx(80.0));
    car.speedKmh = 150.0;
    CHECK(at(speed, car) == doctest::Approx(85.0));
    car.speedKmh = 400.0;
    CHECK(at(speed, car) == doctest::Approx(90.0));
    // No boost is 1 bar
    CHECK(at(R"({"kind": "turbo", "node": "NEEDLE", "minValue": 1, "maxValue": 2, "minAngleDeg": 5, "maxAngleDeg": 50})", car) == doctest::Approx(5.0));
}

TEST_CASE("broken lists of instruments break nothing") {
    const char* const kLists[] = {
        R"({"digitalItems": 3, "revLeds": [], "extFx": {"version": 1, "instruments": 4, "odometers": {}}})",
        R"({"digitalItems": [3, null, {}, {"attach": "BODY", "type": "GEAR", "frame": [1], "size": 1}], "revLeds": {"leds": [3, {}, {"node": "BODY"}]}})",
        R"({"extFx": {"version": 1, "instruments": {"needles": [3, {"kind": "rpm"}, {"kind": "rpm", "node": "NEEDLE", "minValue": "a"},
            {"kind": "speed", "node": "NEEDLE", "curve": [[0], ["a", 3], [1, 2]]}], "indicators": [{"node": "DIAL"}, 3]}}})",
        R"({"extFx": {"version": 1, "odometers": [{"node": "DIAL"}, {"node": "DIAL", "window": [0, 0, 0, 1]}, {"node": "DIAL", "window": [0, 0, 1, 0]}, {"node": "DIAL", "window": [0, 0, "a", 1]}]}})",
    };
    for (const char* list : kLists) {
        CAPTURE(list);
        Model model = dashOf(list);
        const std::size_t nodes = model.nodes.size();
        const CarDash dash(model, {1.0, 2.0});
        CHECK(model.nodes.size() == nodes);
        CarDash::Memory memory;
        const CarDash::Frame frame = dash.update(memory, {}, {}, 0.02);
        CHECK(frame.glow.empty());
        CHECK(frame.needles.empty());
        CHECK(frame.screens.empty());
    }
}
