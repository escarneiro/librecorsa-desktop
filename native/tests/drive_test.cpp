#include "content/body_floor.hpp"
#include "content/car_rig.hpp"
#include "content/recorded_drive.hpp"
#include "content/shadow_casters.hpp"
#include "sim/chase_camera.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <numbers>
#include <string>
#include <vector>

namespace {

struct ChaseFrame {
    double seconds;
    lcd::Vector3 car;
    lcd::Quaternion orientation;
    lcd::Vector3 velocity;
    /// Forward, to the right, up
    lcd::Vector3 g;
    lcd::Vector3 position;
    lcd::Vector3 lookAt;
    lcd::Vector3 up;
    double fieldOfViewDeg;
};

#include "chase_reference.inc"

const std::string kCar =
    LCD_REPOSITORY "/test-content/cars/pontiac-bonneville-1958/cars/bonneville-58/bonneville-58.glb";

std::size_t nodeOf(const lcd::Model& model, const char* name) {
    return static_cast<std::size_t>(std::ranges::find(model.nodes, name, &lcd::Node::name) -
                                    model.nodes.begin());
}

doctest::Approx about(double value) {
    return doctest::Approx(value).epsilon(1e-9).scale(1.0);
}

/// A trace of a car that drives along x at 10 m/s, with a row every 0.1 s
class SmallTrace {
public:
    explicit SmallTrace(std::size_t rows = 11, const std::string& without = "") {
        std::vector<std::string> names{
            "sim.worldPosition.x",   "wheel.LF.rotationRad",  "sim.worldPosition.y",
            "sim.worldPosition.z",   "sim.worldQuaternion.x", "sim.worldQuaternion.y",
            "sim.worldQuaternion.z", "sim.worldQuaternion.w", "vehicle.velocity.x",
            "vehicle.velocity.y",    "vehicle.velocity.z",    "sim.steerAngleNorm",
            "telemetry.lonG",        "telemetry.latG",        "telemetry.downforceN",
            "vehicle.position.x",    "vehicle.position.y",    "vehicle.position.z"};
        for (const char* wheel : {"LF", "RF", "LR", "RR"})
            for (const char* what : {"hubY", "steerRad", "rotationRad"})
                if (const std::string name = std::string("wheel.") + wheel + "." + what;
                    std::ranges::find(names, name) == names.end())
                    names.push_back(name);
        std::erase(names, without);
        std::string header = R"({"tickS":0.1,"rows":)" + std::to_string(rows) + R"(,"constants":[)" +
                             R"({"name":"vehicle.totalMassKg"},{"name":"vehicle.cgToFrontM"},)" +
                             R"({"name":"vehicle.cgToRearM"}],"columns":[)";
        for (const std::string& name : names)
            header += (name == names.front() ? R"({"name":")" : R"(,{"name":")") + name + R"("})";
        header += "]}";
        std::ofstream file(path_, std::ios::binary);
        const auto write = [&](const auto& value) {
            file.write(reinterpret_cast<const char*>(&value), sizeof value);
        };
        file << "LCTRACE1";
        write(static_cast<std::uint32_t>(header.size()));
        file << header;
        for (const double constant : {1000.0, 1.0, 2.0})
            write(constant);
        for (std::size_t i = 0; i < rows; i++)
            for (const std::string& name : names) {
                double value = 0.0;
                if (name == "sim.worldPosition.x" || name == "vehicle.position.x")
                    value = static_cast<double>(i);
                else if (name == "wheel.LF.rotationRad") // 3 rad a row, back after each turn
                    value = std::fmod(3.0 * static_cast<double>(i), 2.0 * std::numbers::pi);
                else if (name == "sim.worldQuaternion.w")
                    value = i % 2 == 0 ? 1.0 : -1.0; // The same turn
                else if (name == "telemetry.latG" || name == "vehicle.position.y")
                    value = 0.5;
                else if (name == "telemetry.downforceN")
                    value = 9810.0;
                write(value);
            }
    }
    ~SmallTrace() { std::filesystem::remove(path_); }
    SmallTrace(const SmallTrace&) = delete;
    SmallTrace& operator=(const SmallTrace&) = delete;

    const std::filesystem::path& path() const { return path_; }

private:
    std::filesystem::path path_ = std::filesystem::temp_directory_path() / "lcd_small.lctrace";
};

} // namespace

TEST_CASE("the chase camera goes where the web version's does") {
    lcd::ChaseCamera camera;
    const lcd::CarShape shape{3.0988, 0.562109, 0.0};
    double worst = 0.0;
    int i = 0;
    for (const ChaseFrame& f : kChaseFrames) {
        lcd::CarPose car;
        // As in the tool: a boost for a while
        car.boosts = i >= 100 && i < 260;
        i++;
        car.position = f.car;
        car.orientation = f.orientation;
        car.velocity = f.velocity;
        car.longitudinalG = f.g.x;
        car.lateralG = f.g.y;
        car.verticalG = f.g.z;
        const auto view = camera.update(f.seconds, car, shape);
        worst = std::max({worst, distance(view.position, f.position), distance(view.lookAt, f.lookAt),
                          distance(view.up, f.up), std::abs(view.fieldOfViewDeg - f.fieldOfViewDeg)});
    }
    CHECK(worst < 1e-9);
}

TEST_CASE("a recorded drive is read, and is smooth between its moments") {
    const SmallTrace trace;
    const lcd::RecordedDrive drive(trace.path());
    CHECK(drive.length() == about(1.0));
    CHECK(drive.shape().wheelbase == about(3.0));
    CHECK(drive.shape().middle == about(-0.5));
    CHECK(drive.shape().gravityHeight == about(0.5));
    for (const double t : {0.0, 0.25, 0.31, 0.999}) {
        const lcd::CarPose car = drive.at(t);
        CHECK(car.position.x == about(10.0 * t));
        CHECK(std::remainder(car.wheels[lcd::kLeftFront].spin - 30.0 * t, 2.0 * std::numbers::pi) ==
              about(0.0));
        CHECK(std::abs(car.orientation.w) == about(1.0));
        CHECK(car.lateralG == about(-0.5));
        CHECK(car.verticalG == about(2.0));
    }
    CHECK(drive.at(-3.0).position.x == about(0.0));
    CHECK(drive.at(99.0).position.x == about(10.0));
}

TEST_CASE("a recording that can't be played says why") {
    CHECK_THROWS_WITH_AS(lcd::RecordedDrive("/nowhere.lctrace"), doctest::Contains("can't be opened"),
                         std::runtime_error);
    {
        const SmallTrace trace;
        std::filesystem::resize_file(trace.path(), std::filesystem::file_size(trace.path()) - 8);
        CHECK_THROWS_WITH_AS(lcd::RecordedDrive(trace.path()), doctest::Contains("cut short"),
                             std::runtime_error);
        std::filesystem::resize_file(trace.path(), 40);
        CHECK_THROWS_AS(lcd::RecordedDrive(trace.path()), std::runtime_error);
    }
    const SmallTrace trace(11, "sim.steerAngleNorm");
    CHECK_THROWS_WITH_AS(lcd::RecordedDrive(trace.path()), doctest::Contains("sim.steerAngleNorm"),
                         std::runtime_error);
}

TEST_CASE("a car at rest is as its model has it") {
    const lcd::Model model = lcd::loadModel(kCar);
    const lcd::CarRig rig(model);
    const auto posed = rig.pose(rig.atRest({}, 0.0), {});
    const auto still = model.worldMatrices();
    double worst = 0.0;
    for (std::size_t n = 0; n < still.size(); n++)
        for (std::size_t i = 0; i < 16; i++)
            worst = std::max(worst, std::abs(posed[n][i] - still[n][i]));
    CHECK(worst < 1e-12);
    REQUIRE(rig.eye(lcd::DrivingView::Cockpit));
    CHECK(rig.eye(lcd::DrivingView::Cockpit)->position == lcd::Vector3{0.355, 1.155, -0.084});
    CHECK(rig.eye(lcd::DrivingView::Cockpit)->fieldOfViewDeg == 60.0);
}

TEST_CASE("a model's origin need not be between its axles") {
    lcd::Model model = lcd::loadModel(kCar);
    const double usual = lcd::CarRig(model).axlesAhead();
    CHECK(std::abs(usual) < 0.1);
    for (lcd::Node& node : model.nodes)
        if (node.name == "WHEEL_LF" || node.name == "WHEEL_RF")
            node.local[14] += 0.3;
    CHECK(lcd::CarRig(model).axlesAhead() == about(usual + 0.15));
    for (lcd::Node& node : model.nodes)
        if (node.name == "WHEEL_LR")
            node.name = "GONE";
    CHECK(lcd::CarRig(model).axlesAhead() == 0.0);
}

TEST_CASE("a body is lowered on its wheels, with the driver") {
    const lcd::Model model = lcd::loadModel(kCar);
    const lcd::CarRig rig(model, 0.1);
    const auto posed = rig.pose(rig.atRest({}, 0.0), {});
    const auto still = model.worldMatrices();
    const auto lowered = [&](const char* name) {
        return still[nodeOf(model, name)][13] - posed[nodeOf(model, name)][13];
    };
    for (const char* name : {"WHEEL_LF", "WHEEL_LF_TYRE", "WHEEL_RR_RIM", "HUB_LR"})
        CHECK(lowered(name) == about(0.0));
    for (const char* name : {"BODY", "STEER"})
        CHECK(lowered(name) == about(0.1));
    REQUIRE(rig.eye(lcd::DrivingView::Cockpit));
    CHECK(rig.eye(lcd::DrivingView::Cockpit)->position.y == about(1.055));
}

TEST_CASE("a body stands at each axle as the converter noted, on wheels that stay") {
    lcd::Model model = lcd::loadModel(kCar);
    const auto still = model.worldMatrices();
    const auto noted = [&](const std::string& rest) {
        lcd::Model car = model;
        car.nodes[nodeOf(car, "CAR")].extras = R"({"wheelbaseM": 3.0)" + rest + "}";
        return lcd::bodySeatOf(car, {});
    };
    const lcd::BodySeat seat = noted(R"(, "bodyRest": {"front": -0.05, "rear": 0.01})");
    const lcd::CarRig level(model);
    const lcd::CarRig rig(model, seat);
    const auto posed = rig.pose(rig.atRest({}, 0.0), {});
    const auto plain = level.pose(level.atRest({}, 0.0), {});
    // What of the body is over each axle rises by what was noted for it
    const lcd::Matrix body =
        lcd::multiply(posed[nodeOf(model, "BODY")], lcd::inverted(plain[nodeOf(model, "BODY")]));
    for (const auto& [wheel, rise] : {std::pair{"WHEEL_LF", -0.05}, std::pair{"WHEEL_LR", 0.01}}) {
        const lcd::Vector3 over = lcd::column(plain[nodeOf(model, wheel)], 3);
        const lcd::Vector3 low{0.0, 0.0, over.z};
        CHECK(lcd::transformed(low, body).y == about(rise).epsilon(2e-3).scale(0.0));
    }
    for (const char* name : {"WHEEL_LF", "WHEEL_RR", "HUB_LR"})
        CHECK(posed[nodeOf(model, name)] == plain[nodeOf(model, name)]);
    // The nose is down, and so is the look from the seat
    const auto cockpit = lcd::DrivingView::Cockpit;
    REQUIRE(rig.eye(cockpit));
    CHECK(rig.eye(cockpit)->pitch - level.eye(cockpit)->pitch ==
          about(std::atan(-0.06 /
                          (still[nodeOf(model, "WHEEL_LF")][14] - still[nodeOf(model, "WHEEL_LR")][14]))));
    CHECK(rig.eye(cockpit)->position.y < level.eye(cockpit)->position.y);

    // None, half of one or one that no car has: by the floor, as without
    const double byFloor = noted("").drop;
    CHECK(byFloor == lcd::floorGap(model, {}).value_or(0.0));
    for (const char* rest :
         {R"(, "bodyRest": {"front": -0.05})", R"(, "bodyRest": {"front": -0.05, "rear": 0.3})",
          R"(, "bodyRest": {"front": "low", "rear": 0.0})", R"(, "bodyRest": 3)"}) {
        CAPTURE(rest);
        CHECK(noted(rest).drop == byFloor);
        CHECK(noted(rest).tilt == 0.0);
    }
}

TEST_CASE("a car of which only the place is known has its wheels as the model does") {
    const lcd::Model model = lcd::loadModel(kCar);
    const lcd::CarRig rig(model);
    const lcd::CarShape shape{3.0988, 0.5, -0.15};
    lcd::CarPose car = rig.atRest({100.0, 5.0, 50.0}, 0.0);
    // Up a slope of 10 %
    car.orientation = {-std::sin(0.05), 0.0, 0.0, std::cos(0.05)};
    rig.standOn(car, shape);
    const auto posed = rig.pose(car, shape);
    const auto still = model.worldMatrices();
    const lcd::Matrix body = rig.body(car, shape);
    for (const char* name : {"WHEEL_LF", "WHEEL_RF", "WHEEL_LR", "WHEEL_RR"}) {
        CAPTURE(name);
        const std::size_t n = nodeOf(model, name);
        const lcd::Matrix wanted = lcd::multiply(body, still[n]);
        for (std::size_t i = 12; i < 15; i++)
            CHECK(std::abs(posed[n][i] - wanted[i]) < 2e-3);
    }
}

TEST_CASE("a car's wheels and steering wheel move the right way") {
    const lcd::Model model = lcd::loadModel(kCar);
    const lcd::CarRig rig(model);
    const lcd::CarShape shape{3.0988, 0.5, -0.15};
    // Turned a quarter to the left, so that it faces +x, and leaning forward
    lcd::CarPose car = rig.atRest({100.0, 5.0, 50.0}, std::numbers::pi / 2.0);
    const double sine = std::sin(0.02);
    car.orientation = {sine * std::sqrt(0.5), std::cos(0.02) * std::sqrt(0.5), -sine * std::sqrt(0.5),
                       std::cos(0.02) * std::sqrt(0.5)};
    for (std::size_t i = 0; i < lcd::kWheels; i++)
        car.wheels[i].hubHeight = 5.3 + 0.01 * static_cast<double>(i);
    car.wheels[lcd::kLeftFront].steer = 0.3;
    car.wheels[lcd::kLeftFront].spin = 0.1;
    car.steering = 0.1;
    const auto posed = rig.pose(car, shape);

    const std::size_t wheel = nodeOf(model, "WHEEL_LF");
    CHECK(posed[wheel][13] == about(5.3));
    CHECK(posed[nodeOf(model, "HUB_LF")][13] == about(5.3));
    CHECK(posed[nodeOf(model, "WHEEL_RR")][13] == about(5.33));
    // The left is towards -z, and the front towards +x
    CHECK(posed[wheel][12] > 101.0);
    CHECK(posed[wheel][14] < 49.5);
    const lcd::Vector3 centre{posed[wheel][12], posed[wheel][13], posed[wheel][14]};
    // Steered left, its front edge goes left; rolling forward, its top goes forward
    const lcd::Vector3 front = lcd::transformed({0.0, 0.0, 0.3}, posed[wheel]) - centre;
    CHECK(front.x > 0.25);
    CHECK(front.z < -0.05);
    const lcd::Vector3 top = lcd::transformed({0.0, 0.3, 0.0}, posed[wheel]) - centre;
    CHECK(top.x > 0.02);
    // The hub steers but doesn't roll: it leans with the car and no more
    const std::size_t hub = nodeOf(model, "HUB_LF");
    const lcd::Vector3 hubTop = lcd::transformed({0.0, 0.3, 0.0}, posed[hub]) -
                                lcd::Vector3{posed[hub][12], posed[hub][13], posed[hub][14]};
    CHECK(hubTop.x < top.x - 0.02);
    // Steering right takes the steering wheel's top to the right, +z here, as far as the car's lock: a tenth of
    // 900 degrees is 45 each way, of 360 only 18
    const std::size_t steer = nodeOf(model, "STEER");
    const auto rimTop = [&](const lcd::CarRig& turning, double steering) {
        lcd::CarPose turned = car;
        turned.steering = steering;
        const auto at = turning.pose(turned, shape);
        return lcd::transformed({0.0, 0.2, 0.0}, at[steer]) - lcd::Vector3{at[steer][12], at[steer][13], at[steer][14]};
    };
    const auto turn = [&](const lcd::CarRig& turning) {
        const lcd::Vector3 straight = rimTop(turning, 0.0);
        const lcd::Vector3 turned = rimTop(turning, 0.1);
        return std::acos(lcd::dot(straight, turned) / (lcd::length(straight) * lcd::length(turned)));
    };
    const lcd::CarRig quick(model, 0.0, 900.0);
    CHECK(rimTop(quick, 0.1).z > rimTop(quick, 0.0).z + 0.1);
    CHECK(turn(quick) == doctest::Approx(std::numbers::pi / 4.0));
    CHECK(turn(rig) == doctest::Approx(std::numbers::pi / 10.0));
}

TEST_CASE("a car's contact shadow lies on the road under it, wherever the body is") {
    const lcd::Model model = lcd::loadModel(kCar);
    const lcd::CarRig rig(model, 0.1);
    const lcd::CarShape shape{3.0988, 0.5, -0.15};
    lcd::CarPose car = rig.atRest({100.0, 5.0, 50.0}, 0.7);
    // A car that isn't driven here: in the plane of its own origin
    CHECK(rig.onRoad(car, shape)[13] == about(5.0));
    // The body has sunk 3 cm
    for (lcd::WheelPose& wheel : car.wheels)
        wheel.road = 5.03;
    lcd::Matrix place = rig.onRoad(car, shape);
    CHECK(place[12] == about(100.0));
    CHECK(place[13] == about(5.03));
    CHECK(place[14] == about(50.0));
    // One wheel on a kerb lifts it by a quarter of that
    car.wheels[lcd::kLeftFront].road = 5.07;
    CHECK(rig.onRoad(car, shape)[13] == about(5.04));
    // Up a hill of 0.2 rad, on a road parallel to the car and 3 cm above its origin along the car's up
    car.orientation = lcd::aroundAxis({1.0, 0.0, 0.0}, -0.2);
    const lcd::CarPose level = rig.atRest({}, 0.0);
    for (std::size_t i = 0; i < lcd::kWheels; i++) {
        const auto wheels = rig.pose(level, shape);
        const double ahead = wheels[nodeOf(model, i == 0   ? "WHEEL_LF"
                                                  : i == 1 ? "WHEEL_RF"
                                                  : i == 2 ? "WHEEL_LR"
                                                           : "WHEEL_RR")][14];
        car.wheels[i].road = 5.0 + ahead * std::sin(0.2) + 0.03 * std::cos(0.2);
    }
    place = rig.onRoad(car, shape);
    CHECK(place[13] == about(5.0 + 0.03 * std::cos(0.2)));
    CHECK(place[14] == about(50.0 - 0.03 * std::sin(0.2)));
}

TEST_CASE("everything in a car but its glass throws a shadow") {
    lcd::Model model;
    model.materials.resize(3);
    model.materials[1].alphaMode = lcd::AlphaMode::Blend;
    model.materials[2].alphaMode = lcd::AlphaMode::Mask;
    lcd::Mesh mesh;
    mesh.parts.resize(4);
    for (std::size_t i = 0; i < 3; i++)
        mesh.parts[i].material = i;
    model.meshes.push_back(mesh);
    model.nodes.resize(2);
    model.nodes[1].mesh = 0;
    lcd::findCarCasters(model);
    CHECK(model.nodes[0].casts.empty());
    CHECK(model.nodes[1].casts == std::vector<bool>{true, false, true, true});
    // The web's footprints: a road car's for the Scirocco, a classic racer's for the two Skylines
    CHECK(lcd::contactFootprint("vw-scirocco-gtx") == std::array{2.5, 5.1});
    CHECK(lcd::contactFootprint("nissan-r33-jgtc") == std::array{2.5, 5.3});
    CHECK(lcd::contactFootprint("nissan-r32-jtcc") == std::array{2.5, 5.3});
    CHECK(lcd::contactFootprint("amg-gt3") == std::array{2.7, 5.6});
    CHECK(lcd::contactFootprint("lc-gt3") == std::array{2.7, 5.6});
    CHECK(lcd::contactFootprint("lc-lmdh") == std::array{2.6, 5.9});
    CHECK(lcd::contactFootprint("lc25") == std::array{2.6, 6.4});
    CHECK(lcd::contactFootprint("lc26") == std::array{2.6, 6.4});
}

TEST_CASE("a model without a car's parts stays as it is") {
    lcd::Model model;
    model.nodes.push_back({"thing", lcd::placement({1.0, 2.0, 3.0}, {}), std::nullopt, {}, std::nullopt,
                           R"({"cameras":{"cockpit":{"pos":"here"}}})", false, std::nullopt});
    const lcd::CarRig rig(model);
    CHECK_FALSE(rig.eye(lcd::DrivingView::Cockpit));
    CHECK_FALSE(rig.eye(lcd::DrivingView::Bumper));
    CHECK_FALSE(rig.eye(lcd::DrivingView::Hood));
    CHECK(rig.pose(rig.atRest({}, 0.0), {})[0] == model.nodes[0].local);
}
