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

namespace {

/// A made-up car whose driver works a gear lever: a clip for the right arm, and one for the car's lever
Model leverCar() {
    // One whose steering moves the arm's nodes too, and not only turns them
    Model model = modelOf(reference()["cars"][1]);
    const auto number = [&](std::string_view name) {
        const auto found = std::ranges::find(model.nodes, name, &Node::name);
        REQUIRE(found != model.nodes.end());
        return static_cast<std::size_t>(found - model.nodes.begin());
    };
    const auto turned = [](double angle) {
        const Quaternion q = aroundAxis({1.0, 0.0, 0.0}, angle);
        return std::array{static_cast<float>(q.x), static_cast<float>(q.y), static_cast<float>(q.z), static_cast<float>(q.w)};
    };
    const auto clip = [&](const char* name, std::size_t node, double first, double last, float end) {
        AnimationChannel c{node, AnimationChannel::Path::Turn, false, {0.0F, end}, {}};
        for (const double angle : {first, last})
            for (const float v : turned(angle))
                c.values.push_back(v);
        model.animations.push_back({name, {c}});
    };
    clip("shift_lever", number("DRV_RIG_HAND_R"), 1.0, 2.0, 2.0F);
    clip("shift_car", number("MIRROR"), 0.0, 0.5, 1.0F);
    model.animations[model.animations.size() - 2].channels.push_back(
        {number("DRV_RIG_Finger_R"), AnimationChannel::Path::Position, false, {0.0F}, {1.0F, 2.0F, 3.0F}});
    // Not the driver's to move
    model.animations[model.animations.size() - 2].channels.push_back(
        {number("MIRROR"), AnimationChannel::Path::Position, false, {0.0F}, {9.0F, 9.0F, 9.0F}});
    model.nodes[number("DRIVER")].extras =
        R"({"hide":[],"steer":{"clip":"steer","clipLockDeg":300},"shift":{"blendMs":100,"positiveMs":300,)"
        R"("staticMs":50,"negativeMs":200,"lever":{"clip":"shift_lever","hand":"R","car":"shift_car"}}})";
    return model;
}

Matrix placeOf(const Model& model, const std::vector<CarDriver::Posed>& figure, std::string_view name) {
    for (const auto& part : figure)
        if (model.nodes[part.node].name == name)
            return part.local;
    FAIL("not moved");
    return {};
}

double apart(const Matrix& a, const Matrix& b) {
    double most = 0.0;
    for (std::size_t i = 0; i < 16; i++)
        most = std::max(most, std::abs(a[i] - b[i]));
    return most;
}

} // namespace

TEST_CASE("the hand goes to the gear lever and back") {
    const Model model = leverCar();
    const auto driver = CarDriver::in(model);
    REQUIRE(driver);
    const auto turnOf = [](double angle, const Matrix& like) {
        const Placement at = takenApart(like);
        return placement(at.position, aroundAxis({1.0, 0.0, 0.0}, angle), at.scale);
    };
    // The same at any frame rate: how far on, after this many milliseconds
    for (const int frame : {1, 5, 10, 50}) {
        CAPTURE(frame);
        CarDriver::Memory memory;
        CarDriver::Memory steering;
        for (int ms = -frame; ms <= 900; ms += frame) {
            CAPTURE(ms);
            const double rim = 40.0;
            const auto figure = driver->pose(memory, {rim, CarDriver::Movement{ms < 0 ? 1 : 2, 0.0, 0.0}, ms <= 0 ? 0.0 : frame / 1000.0});
            const auto wheel = driver->pose(steering, {rim, CarDriver::Movement{1, 0.0, 0.0}, 0.0});
            const Matrix hand = placeOf(model, figure, "DRV_RIG_HAND_R");
            const Matrix lever = placeOf(model, figure, "MIRROR");
            const auto isAt = [&](double lever01) {
                CHECK(apart(hand, turnOf(1.0 + lever01, hand)) < 1e-6);
                CHECK(apart(lever, turnOf(0.5 * lever01, lever)) < 1e-6);
            };
            // Gone from the wheel at 100, the lever moved at 400, held to 450, back at 650, on the wheel at 750
            if (ms <= 0 || ms >= 750)
                CHECK(apart(hand, placeOf(model, wheel, "DRV_RIG_HAND_R")) < 1e-9);
            else if (ms == 50 || ms == 700) {
                CHECK(apart(hand, placeOf(model, wheel, "DRV_RIG_HAND_R")) > 0.05);
                CHECK(apart(hand, turnOf(1.0, hand)) > 0.05);
            } else if (ms >= 100 && ms <= 400)
                isAt((ms - 100) / 300.0);
            else if (ms > 400 && ms <= 450)
                isAt(1.0);
            else if (ms > 450 && ms <= 650)
                isAt(1.0 - (ms - 450) / 200.0);
            // Slowly off the wheel and slowly on to it, the finger's place too; what the clip leaves alone stays as steered
            const double off = std::clamp(std::min(ms, 750 - ms) / 100.0, 0.0, 1.0);
            const double share = off * off * (3.0 - 2.0 * off);
            const Vector3 finger = column(placeOf(model, wheel, "DRV_RIG_Finger_R"), 3);
            const Vector3 there = finger + (Vector3{1.0, 2.0, 3.0} - finger) * share;
            CHECK(length(column(placeOf(model, figure, "DRV_RIG_Finger_R"), 3) - there) < 1e-6);
            CHECK(length(column(hand, 3) - column(placeOf(model, wheel, "DRV_RIG_HAND_R"), 3)) < 1e-9);
            CHECK(apart(placeOf(model, figure, "DRV_RIG_HAND_L"), placeOf(model, wheel, "DRV_RIG_HAND_L")) == 0.0);
        }
    }
}

TEST_CASE("gears that follow quickly keep the hand at the lever, without a jump") {
    const Model model = leverCar();
    const auto driver = CarDriver::in(model);
    REQUIRE(driver);
    // The next gear comes at each moment of the first one's way
    for (int next = 20; next < 800; next += 40) {
        CAPTURE(next);
        CarDriver::Memory memory;
        std::optional<Matrix> before;
        double furthest = 0.0;
        int back = 0;
        for (int ms = 0; ms < 2000; ms += 4) {
            const int gear = ms < 4 ? 4 : ms < next ? 3 : 2;
            const auto figure = driver->pose(memory, {0.0, CarDriver::Movement{gear, 0.0, 0.0}, 0.004});
            const Matrix hand = placeOf(model, figure, "DRV_RIG_HAND_R");
            if (before)
                CHECK(apart(hand, *before) < 0.12);
            before = hand;
            if (ms > next)
                furthest = std::max(furthest, memory.onLever);
            if (memory.hand != CarDriver::Memory::Hand::OnWheel)
                back = ms;
        }
        // It got to the lever for the second one too, and home in the end
        CHECK(furthest == 1.0);
        CHECK(back > next + 200);
        CHECK(back < next + 760);
        CHECK(memory.offWheel == 0.0);
        CHECK(memory.onLever == 0.0);
    }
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
          R"({"hide":[],"shift":{"lever":{"clip":"steer","car":4}}})",
          R"({"hide":[],"shift":{"blendMs":-1,"lever":{"clip":"nothing","car":"steer"}}})", R"({"hide":[],"steer":{"clip":7,"clipLockDeg":100},"shift":[],"head":{"node":"DRIVER"},"lod":3})",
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
