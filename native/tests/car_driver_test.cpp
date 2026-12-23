// The driver in a converted car, against the web's own driver code on Three.js (tools/driver-reference.ts)
#include "content/car_driver.hpp"
#include "content/car_rig.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace lcd;
using Json = nlohmann::json;

const std::filesystem::path kRepository = LCD_REPOSITORY;

const Json& reference() {
    static const Json all = [] {
        // Or a car of one's own, checked locally (the tool's MODEL)
        const char* other = std::getenv("LCD_DRIVER_REFERENCE");
        std::ifstream in(other ? std::filesystem::path(other) : kRepository / "native/tests/car_driver_reference.json");
        REQUIRE(in);
        return Json::parse(in);
    }();
    return all;
}

std::vector<std::byte> decoded(const std::string& base64) {
    static constexpr std::string_view kDigits = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::vector<std::byte> out;
    unsigned bits = 0;
    int have = 0;
    for (const char c : base64) {
        if (c == '=')
            break;
        bits = bits << 6 | static_cast<unsigned>(kDigits.find(c));
        if ((have += 6) >= 8)
            out.push_back(static_cast<std::byte>(bits >> (have -= 8) & 0xFF));
    }
    return out;
}

Model modelOf(const Json& car) {
    if (car.contains("file"))
        return loadModel(kRepository / car["file"].get<std::string>());
    return parseModel(decoded(car["glb"].get<std::string>()));
}

CarDriver::Frame frameOf(const Json& from) {
    CarDriver::Frame frame{from["rimDeg"].get<double>(), std::nullopt, from["seconds"].get<double>()};
    if (const Json& m = from["movement"]; !m.is_null())
        frame.movement = {m["gear"].get<int>(), m["lateralG"].get<double>(), m["longitudinalG"].get<double>()};
    return frame;
}

/// As model.vert does it
Vector3 bent(const Model& model, const std::vector<Matrix>& world, const Skin& skin, const MeshPart& part,
             std::size_t vertex) {
    const auto& p = part.vertices[vertex].position;
    Vector3 out;
    for (std::size_t i = 0; i < 4; i++) {
        const std::size_t joint = part.skinned[vertex].joints[i];
        const Matrix now = multiply(world[skin.joints[joint]], skin.toJoint[joint]);
        out = out + transformed({p[0], p[1], p[2]}, now) * double{part.skinned[vertex].weights[i]};
    }
    CHECK(model.skins.size() > 0);
    return out;
}

std::vector<std::size_t> sorted(std::vector<std::size_t> list) {
    std::ranges::sort(list);
    return list;
}

} // namespace

TEST_CASE("the driver moves as the web's does") {
    std::size_t vertices = 0;
    std::size_t bodies = 0;
    double worst = 0.0;
    // Counted apart, as a broken number is neither far nor near
    std::size_t wrong = 0;
    const auto apart = [&](double distance) {
        worst = std::max(worst, distance);
        wrong += distance < 1e-6 ? 0 : 1;
    };
    double moved = 0.0;
    for (const Json& car : reference()["cars"]) {
        CAPTURE(&car - &reference()["cars"][0]);
        Model model = modelOf(car);
        const auto driver = CarDriver::in(model);
        REQUIRE(driver);
        CHECK(sorted(driver->head()) == car["head"].get<std::vector<std::size_t>>());
        CHECK(sorted(driver->body()) == car["body"].get<std::vector<std::size_t>>());
        CarDriver::Memory memory;
        Vector3 before;
        for (const Json& expected : car["frames"]) {
            for (const CarDriver::Posed& part : driver->pose(memory, frameOf(expected)))
                model.nodes[part.node].local = part.local;
            const std::vector<Matrix> world = model.worldMatrices();
            for (const Json& mesh : expected["vertices"]) {
                const Node& node = model.nodes[mesh["node"].get<std::size_t>()];
                REQUIRE(node.skin);
                const Skin& skin = model.skins[*node.skin];
                const MeshPart& part = model.meshes[*node.mesh].parts.at(0);
                const Json& all = mesh["all"];
                for (std::size_t i = 0; i < all.size() / 3; i++) {
                    const Vector3 at = bent(model, world, skin, part, i * mesh["step"].get<std::size_t>());
                    const Vector3 there{all[3 * i].get<double>(), all[3 * i + 1].get<double>(), all[3 * i + 2].get<double>()};
                    apart(length(at - there));
                    vertices++;
                    if (i == 0) {
                        moved = std::max(moved, length(at - before));
                        before = at;
                    }
                }
            }
            for (const Json& mesh : expected["rigid"]) {
                const Matrix& at = world[mesh["node"].get<std::size_t>()];
                for (std::size_t i = 0; i < 16; i++)
                    apart(std::abs(at[i] - mesh["at"][i].get<double>()));
                bodies++;
            }
        }
    }
    MESSAGE(vertices << " vertices and " << bodies << " solid parts, " << worst << " m apart at most");
    CHECK(vertices > 1000);
    CHECK(bodies > 0);
    CHECK(moved > 0.01);
    CHECK(wrong == 0);
}

TEST_CASE("the simple figure for far off isn't drawn beside the driver") {
    for (const Json& car : reference()["cars"]) {
        Model model = modelOf(car);
        hideDistantDriver(model);
        for (std::size_t n = 0; n < model.nodes.size(); n++)
            if (car["distant"] == n)
                CHECK(model.nodes[n].hidden);
            else
                CHECK_FALSE(model.nodes[n].hidden);
    }
}

TEST_CASE("a car's rig puts the driver in the car") {
    const Json& car = reference()["cars"][0];
    const Model model = modelOf(car);
    const CarRig rig(model, 0.0, 400.0);
    REQUIRE(rig.driver());
    CarPose at = rig.atRest({}, 0.0);
    at.steering = -0.25;
    CHECK(rig.rimDegrees(at) == doctest::Approx(-50.0));
    CarDriver::Memory memory;
    const auto figure = rig.driver()->pose(memory, {rig.rimDegrees(at), std::nullopt, 0.01});
    REQUIRE_FALSE(figure.empty());
    // The clip moves a mirror too, which isn't the driver's
    for (const CarDriver::Posed& part : figure)
        CHECK(model.nodes[part.node].name.starts_with("DRV_"));
    const std::size_t hand = figure.front().node;
    CHECK(rig.pose(at, {}, figure)[hand] != rig.pose(at, {})[hand]);
    // The car takes the figure along
    CarPose away = at;
    away.position = away.position + Vector3{10.0, 0.0, 0.0};
    CHECK(rig.pose(away, {}, figure)[hand][12] - rig.pose(at, {}, figure)[hand][12] == doctest::Approx(10.0));
}

TEST_CASE("a car without a driver, or with damaged notes on one") {
    CHECK_FALSE(CarDriver::in(Model{}));
    const Json& car = reference()["cars"][0];
    Model model = modelOf(car);
    const auto node = std::ranges::find(model.nodes, "DRIVER", &Node::name);
    REQUIRE(node != model.nodes.end());
    for (const char* notes : {"", "[]", "{", R"({"hide":"DRV_HELMET"})"}) {
        node->extras = notes;
        CHECK_FALSE(CarDriver::in(model));
        hideDistantDriver(model);
    }
    for (const char* notes :
         {R"({"hide":[1,null]})", R"({"hide":[],"steer":{"clip":"steer","clipLockDeg":0}})",
          R"({"hide":[],"steer":{"clip":7,"clipLockDeg":100},"shift":[],"head":{"node":"DRIVER"},"lod":3})",
          R"({"hide":["DRIVER"],"steer":7,"shift":{"positiveMs":-5,"negativeMs":"x"},"head":{"node":"nowhere"}})"}) {
        CAPTURE(notes);
        node->extras = notes;
        const auto driver = CarDriver::in(model);
        REQUIRE(driver);
        CarDriver::Memory memory;
        for (int gear = 0; gear < 3; gear++)
            for (const auto& part : driver->pose(memory, {50.0, CarDriver::Movement{gear, 1.0, 1.0}, 0.02}))
                for (const double v : part.local)
                    CHECK(std::isfinite(v));
        hideDistantDriver(model);
    }
}

TEST_CASE("skins and clips that reach past their lists are refused") {
    std::string file;
    for (const std::byte b : decoded(reference()["cars"][0]["glb"].get<std::string>()))
        file += static_cast<char>(b);
    const auto changed = [&](const std::string& from, const std::string& to) {
        REQUIRE(from.size() == to.size());
        std::string other = file;
        const auto at = other.find(from);
        REQUIRE(at != std::string::npos);
        other.replace(at, from.size(), to);
        std::vector<std::byte> bytes;
        for (const char c : other)
            bytes.push_back(static_cast<std::byte>(c));
        return parseModel(bytes);
    };
    CHECK_NOTHROW(changed(R"("skins")", R"("skins")"));
    // The suit with the gloves' few bones
    CHECK_THROWS_WITH(changed(R"("skin":0)", R"("skin":1)"), doctest::Contains("impossible bones"));
    // A bone past the nodes
    CHECK_THROWS_WITH(changed(R"("skins":[{"joints":[11)", R"("skins":[{"joints":[99)"), doctest::Contains("impossible bone"));
    // More bones than there are matrices for
    CHECK_THROWS_WITH(changed(R"("count":9,"type":"MAT4")", R"("count":8,"type":"MAT4")"), doctest::Contains("a skin whose lists"));
    // Three numbers a key where four are read
    CHECK_THROWS_WITH(changed(R"("path":"translation")", R"("path":"rotation"   )"), doctest::Contains("shape"));
}
