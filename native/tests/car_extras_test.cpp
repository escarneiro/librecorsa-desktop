// The parts of a car that its mod opens and moves, against the web's (tests/car_extras_reference.json, from
// tools/car-extras-reference.ts), and what the port leaves still
#include "content/car_extras.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>

namespace {

using namespace lcd;
using Json = nlohmann::json;

namespace made_extras {

const Json& reference() {
    static const Json all = [] {
        std::ifstream in(std::filesystem::path(LCD_REPOSITORY) / "native/tests/car_extras_reference.json");
        REQUIRE(in);
        return Json::parse(in);
    }();
    return all;
}

Vector3 vectorIn(const Json& v) {
    return {v[0].get<double>(), v[1].get<double>(), v[2].get<double>()};
}

/// The nodes are at 1 and on, under the car
Model modelOf(const Json& car) {
    Model model;
    Node top;
    top.name = "CAR";
    top.local = placement({}, {});
    top.extras = Json{{"extFx", car["extFx"]}}.dump();
    model.nodes.push_back(top);
    for (const Json& n : car["nodes"]) {
        Node node;
        node.name = n["name"].get<std::string>();
        const Json& q = n["turn"];
        node.local =
            placement(vectorIn(n["position"]),
                      {q[0].get<double>(), q[1].get<double>(), q[2].get<double>(), q[3].get<double>()},
                      vectorIn(n["scale"]));
        node.parent = 0;
        model.nodes.front().children.push_back(model.nodes.size());
        model.nodes.push_back(node);
    }
    model.roots = {0};
    model.scenes.push_back({"", "", {0}});
    model.shownScene = 0;
    for (const Json& c : car["clips"]) {
        Animation clip{c["name"].get<std::string>(), {}};
        for (const Json& ch : c["channels"]) {
            const std::string path = ch["path"].get<std::string>();
            clip.channels.push_back({ch["node"].get<std::size_t>() + 1,
                                     path == "position"     ? AnimationChannel::Path::Position
                                     : path == "quaternion" ? AnimationChannel::Path::Turn
                                                            : AnimationChannel::Path::Scale,
                                     false, ch["times"].get<std::vector<float>>(),
                                     ch["values"].get<std::vector<float>>()});
        }
        model.animations.push_back(std::move(clip));
    }
    return model;
}

double farthest(const Matrix& a, const Json& b) {
    double out = 0.0;
    for (std::size_t i = 0; i < 16; i++)
        out = std::max(out, std::abs(a[i] - b[i].get<double>()));
    return out;
}

} // namespace made_extras

} // namespace

TEST_CASE("a car's doors, bonnet and wings move as the web's do") {
    using namespace made_extras;
    std::size_t moved = 0;
    std::size_t seen = 0;
    double worst = 0.0;
    for (const Json& car : reference()["cars"]) {
        const Model model = modelOf(car);
        const CarExtras extras(model);
        CAPTURE(car["extFx"].dump());
        for (std::size_t i = 0; i < 8; i++) {
            CHECK(extras.switches().there[i] == car["there"][i].get<bool>());
            CHECK(extras.switches().opens[i] == car["opens"][i].get<bool>());
            CHECK(extras.switches().on[i] == car["start"][i].get<bool>());
        }
        CarExtras::Memory memory;
        for (const Json& frame : car["frames"]) {
            CarReadings readings;
            readings.throttle = frame["car"][0].get<double>();
            readings.brake = frame["car"][1].get<double>();
            readings.gear = frame["car"][2].get<int>();
            readings.rpm = frame["car"][3].get<double>();
            readings.speedKmh = frame["car"][4].get<double>();
            CarSurroundings around;
            around.headlights = frame["around"][0].get<bool>();
            around.rain = frame["around"][1].get<double>();
            for (std::size_t i = 0; i < 8; i++)
                around.switches[i] = frame["around"][2][i].get<bool>();
            const auto posed = extras.pose(memory, readings, around, frame["seconds"].get<double>());
            if (frame["places"].is_null())
                continue;
            std::vector<Matrix> places;
            for (const Node& node : model.nodes)
                places.push_back(node.local);
            for (const CarDriver::Posed& p : posed)
                places[p.node] = p.local;
            for (std::size_t n = 0; n < frame["places"].size(); n++) {
                worst = std::max(worst, farthest(places[n + 1], frame["places"][n]));
                seen++;
                moved += farthest(model.nodes[n + 1].local, frame["places"][n]) > 1e-3 ? 1 : 0;
            }
        }
    }
    CHECK(worst < 1e-9);
    CHECK(seen > 2000);
    CHECK(moved > 1000);
}

TEST_CASE("a wing that moves what a switch opens is no wing") {
    using namespace made_extras;
    const Json turn = {{"node", "HOOD"}, {"axis", {1.0, 0.0, 0.0}}, {"angleDeg", 40.0}};
    Json car = {
        {"nodes",
         Json::array(
             {{{"name", "HOOD"}, {"position", {0, 0, 0}}, {"turn", {0, 0, 0, 1}}, {"scale", {1, 1, 1}}}})},
        {"clips", Json::array()},
        {"extFx",
         {{"version", 1},
          {"animations",
           {{{"kind", "wing"}, {"source", "speed"}, {"minInput", 0}, {"maxInput", 50}, {"procedural", turn}},
            {{"kind", "hood"}, {"source", "extra_b"}, {"durationS", 1.0}, {"procedural", turn}}}}}}};
    const auto opens = [](const Json& made, bool pressed) {
        CarExtras::Memory memory;
        CarReadings fast;
        fast.speedKmh = 200.0;
        CarSurroundings around;
        around.switches[1] = pressed;
        const CarExtras extras(modelOf(made));
        std::vector<CarDriver::Posed> posed;
        for (int i = 0; i < 20; i++)
            posed = extras.pose(memory, fast, around, 0.1);
        REQUIRE(posed.size() == 1);
        return std::acos(posed.front().local[5]) * 180.0 / std::acos(-1.0);
    };
    CHECK(opens(car, false) == doctest::Approx(0.0));
    CHECK(opens(car, true) == doctest::Approx(40.0));
    car["extFx"]["animations"].erase(1);
    CHECK(opens(car, false) == doctest::Approx(40.0));
    // The wipers move by themselves (content/car_wipers)
    car["extFx"]["animations"][0]["kind"] = "wiper";
    CarExtras::Memory memory;
    CHECK(CarExtras(modelOf(car)).pose(memory, {}, {}, 0.1).empty());
    // A car without any
    CHECK(CarExtras().pose(memory, {}, {}, 0.1).empty());
}
