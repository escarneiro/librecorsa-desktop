// The panels of a car that bend in a hit, against the web's (tests/car_dents_reference.json, from
// tools/car-dents-reference.ts)
#include "content/car_dents.hpp"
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

namespace made_dents {

const Json& reference() {
    static const Json all = [] {
        std::ifstream in(std::filesystem::path(LCD_REPOSITORY) / "native/tests/car_dents_reference.json");
        REQUIRE(in);
        return Json::parse(in);
    }();
    return all;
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
        const auto three = [](const Json& v) {
            return Vector3{v[0].get<double>(), v[1].get<double>(), v[2].get<double>()};
        };
        Node node;
        node.name = n["name"].get<std::string>();
        const Json& q = n["turn"];
        node.local =
            placement(three(n["position"]),
                      {q[0].get<double>(), q[1].get<double>(), q[2].get<double>(), q[3].get<double>()},
                      three(n["scale"]));
        node.parent = 0;
        model.nodes.front().children.push_back(model.nodes.size());
        model.nodes.push_back(node);
    }
    model.roots = {0};
    model.scenes.push_back({"", "", {0}});
    model.shownScene = 0;
    return model;
}

double farthest(const Matrix& a, const Json& b) {
    double out = 0.0;
    for (std::size_t i = 0; i < 16; i++)
        out = std::max(out, std::abs(a[i] - b[i].get<double>()));
    return out;
}

} // namespace made_dents

} // namespace

TEST_CASE("bonnets and tails bend as the web's do, open ones too") {
    using namespace made_dents;
    std::size_t bent = 0;
    double worst = 0.0;
    REQUIRE(reference()["cars"].size() == 60);
    for (const Json& car : reference()["cars"]) {
        const Model model = modelOf(car);
        const CarExtras extras(model);
        const CarDents dents(model);
        CAPTURE(car["extFx"].dump());
        CarExtras::Memory open;
        CarDents::Memory memory;
        for (const Json& frame : car["frames"]) {
            CarReadings readings;
            readings.brokenFront = frame["car"][0].get<double>();
            readings.brokenRear = frame["car"][1].get<double>();
            readings.speedKmh = frame["car"][2].get<double>();
            CarSurroundings around;
            around.switches[1] = frame["car"][3].get<int>() != 0;
            const double seconds = frame["car"][4].get<double>();
            const auto moved = extras.pose(open, readings, around, seconds);
            const auto posed = dents.pose(memory, readings, seconds, moved);
            if (frame["places"].is_null())
                continue;
            std::vector<Matrix> places;
            for (const Node& node : model.nodes)
                places.push_back(node.local);
            for (const auto* some : {&moved, &posed})
                for (const CarDriver::Posed& p : *some)
                    places[p.node] = p.local;
            for (std::size_t n = 0; n < frame["places"].size(); n++)
                worst = std::max(worst, farthest(places[n + 1], frame["places"][n]));
            bent += posed.size();
        }
    }
    CHECK(worst < 1e-9);
    CHECK(bent > 1000);
}

TEST_CASE("a bent bonnet stays as it is in a pause, and springs back when it is repaired") {
    using namespace made_dents;
    const Json car = {
        {"nodes",
         Json::array(
             {{{"name", "HOOD"}, {"position", {0, 0, 0}}, {"turn", {0, 0, 0, 1}}, {"scale", {1, 1, 1}}}})},
        {"extFx",
         {{"version", 1},
          {"physicsMeshFx", {{{"kind", "deforming_hood"}, {"nodes", {"HOOD"}}, {"amplitudeM", 0.01}}}}}}};
    const CarDents dents(modelOf(car));
    REQUIRE(dents.any());
    CarDents::Memory memory;
    CarReadings broken;
    broken.brokenFront = 1.0;
    broken.speedKmh = 200.0;
    CHECK(dents.pose(memory, {}, 0.1, {}).empty());
    CHECK(dents.pose(memory, broken, 0.0, {}).empty());
    dents.pose(memory, broken, 0.1, {});
    const auto before = dents.pose(memory, broken, 0.1, {});
    REQUIRE(before.size() == 1);
    // Up by five times what it gives, in time
    CHECK(before.front().local[13] > 0.03);
    CHECK(before.front().local[13] < 0.06);
    const auto paused = dents.pose(memory, broken, 0.0, {});
    REQUIRE(paused.size() == 1);
    CHECK(paused.front().local == before.front().local);
    CHECK(dents.pose(memory, {}, 0.1, {}).empty());
    CHECK(!CarDents().any());
    CHECK(CarDents().pose(memory, broken, 0.1, {}).empty());
}
