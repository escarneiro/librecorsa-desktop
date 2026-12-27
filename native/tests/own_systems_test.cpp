// The systems of an Assetto Corsa car that only the desktop version drives (`desktop` in physics.json).
//
// "handling probe" is a tool, not a check: LCD_HANDLING_CAR=<car's model.glb> brakes and floors that car in corners on
// flat ground and counts the spins. LCD_HANDLING_PRESET=pro for its own aids; LCD_HANDLING_TC a level;
// LCD_HANDLING_DRIVER=holds with steering that keeps the corner's load, not held still; =catches also countersteers
// against a slide, 0.2 s late and by 200 degrees of the wheel a second at most; =firmly twice as much and as fast.
#include "content/car_file.hpp"
#include "content/track_file.hpp"
#include "sim/car_control.hpp"
#include "sim/driven_car.hpp"
#include "sim/ground.hpp"
#include "sim/track.hpp"
#include "sim/vehicle.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <numbers>
#include <string>

namespace {

using doctest::Approx;
constexpr double kDegree = std::numbers::pi / 180.0;

/// The Scirocco with these systems, and a differential that adds nothing by itself
lcd::CarData carWith(const std::string& desktop) {
    return lcd::changedCar("vw-scirocco-gtx",
                           R"({"format":1,"profile":{"config":{"differential":{"settings":{"power":0,"coast":0,"preload":7}}}},)"
                           R"("desktop":)" + desktop + "}");
}
std::string constant(const std::string& name, double value) {
    const std::string v = std::to_string(value);
    return "{\"" + name + R"(":[{"input":"none","combine":"add","lut":[[0,)" + v + "],[1," + v + R"(]],"min":-1000,"max":1000}]})";
}

/// Driven for some seconds at some speed
struct Drive {
    explicit Drive(const lcd::CarData& car, double speed = 25.0) : vehicle(car, ground, 0) {
        vehicle.place({0.0, 0.0}, 0.0, speed);
    }
    void go(double seconds, const lcd::DriverInput& input) {
        for (int i = 0; i < std::lround(seconds / lcd::kVehicleStep); i++)
            vehicle.step(input);
    }
    lcd::FlatGround ground{0.0};
    lcd::Vehicle vehicle;
};

} // namespace

TEST_CASE("own systems: a control goes through its tables, within their limits and behind its input") {
    using I = lcd::ControlInput;
    lcd::ControlReadings now{};
    now[static_cast<std::size_t>(I::Gear)] = 2.0;
    now[static_cast<std::size_t>(I::Throttle)] = 1.0;
    lcd::RunningControl control({{.input = I::Gear, .table = {{1, 10}, {3, 30}}, .least = 0, .most = 100},
                                 {.input = I::Throttle, .multiplies = true, .table = {{0, 1}, {1, 3}}, .least = 0, .most = 50, .lag = 0.5},
                                 {.table = {{0, -4}}, .least = 0, .most = 48}});
    CHECK(control.exists());
    CHECK_FALSE(lcd::RunningControl().exists());
    CHECK(control.step(now, 0.1) == 46.0); // 20 x 3 held at 50, less 4
    now[static_cast<std::size_t>(I::Throttle)] = 0.0;
    const double late = 3.0 + (1.0 - 3.0) * (1.0 - std::exp(-0.2));
    CHECK(control.step(now, 0.1) == Approx(20.0 * late > 50.0 ? 46.0 : 20.0 * late - 4.0));
    for (int i = 0; i < 100; i++)
        control.step(now, 0.1);
    CHECK(control.step(now, 0.1) == Approx(16.0));
    now[static_cast<std::size_t>(I::Throttle)] = 0.25;
    control.reset();
    CHECK(control.step(now, 0.1) == Approx(26.0));
}

TEST_CASE("own systems: the file's values reach the car, and wrong ones are refused") {
    const lcd::CarData car = carWith(
        R"({"toeDeg":{"front":0.1,"rear":-0.2},"brakeLock":{"power":{"torqueNm":250,"deadZone":0.02,"fullSpin":0.15},"coast":{"torqueNm":300,"deadZone":0.05,"fullSpin":0.2}}})");
    CHECK(car.front.toe == Approx(0.1 * kDegree).epsilon(1e-9));
    CHECK(car.rear.toe == Approx(-0.2 * kDegree).epsilon(1e-9));
    REQUIRE(car.differential.byBrakes);
    CHECK(car.differential.byBrakes->power.most == 250.0);
    CHECK(car.differential.byBrakes->coast.full == 0.2);
    CHECK(car.differential.preload == 7.0);
    CHECK(car.controls.locking.empty());
    // It stands in the preload's place
    CHECK(carWith(constant("diffLockNm", 90)).differential.preload == 0.0);

    for (const char* wrong :
         {"[]", R"({"toe":1})", R"({"toeDeg":{"front":1}})", R"({"diffLockNm":[]})",
          R"({"diffLockNm":[{"input":"moon","combine":"add","lut":[[0,1]],"min":0,"max":1}]})",
          R"({"diffLockNm":[{"input":"gear","combine":"less","lut":[[0,1]],"min":0,"max":1}]})",
          R"({"diffLockNm":[{"input":"gear","combine":"add","lut":[[1,1],[1,2]],"min":0,"max":1}]})",
          R"({"diffLockNm":[{"input":"gear","combine":"add","lut":[[0,1]],"min":2,"max":1}]})",
          R"({"diffLockNm":[{"input":"gear","combine":"add","lut":[[0,1]],"min":0,"max":1,"more":1}]})"}) {
        CAPTURE(wrong);
        CHECK_THROWS(carWith(wrong));
    }
    // The web version passes over it all
    CHECK(lcd::physicsFileProblems("vw-scirocco-gtx", R"({"format":1,"profile":{},"desktop":{"toe":1}})").empty());
}

TEST_CASE("own systems: what a control can go by is what the car does") {
    struct Row {
        const char* name;
        double (*value)(const lcd::Vehicle&);
    };
    static const auto angle = [](const lcd::Vehicle& v, std::size_t i) { return v.state().wheels[i].slipAngle / kDegree; };
    const std::array rows{
        Row{"none", [](const lcd::Vehicle&) { return 0.0; }},
        Row{"throttle", [](const lcd::Vehicle&) { return 0.4; }},
        Row{"brake", [](const lcd::Vehicle&) { return 0.15; }},
        Row{"gear", [](const lcd::Vehicle& v) { return double(v.state().drive.gear); }},
        Row{"speedKmh", [](const lcd::Vehicle& v) { return v.speed() * 3.6; }},
        Row{"rpm", [](const lcd::Vehicle& v) { return v.engineRpm(); }},
        // The Scirocco drives its front wheels
        Row{"slipRatioMax", [](const lcd::Vehicle& v) { return std::max(v.state().wheels[0].slipRatio, v.state().wheels[1].slipRatio); }},
        Row{"slipRatioAvg", [](const lcd::Vehicle& v) { return (v.state().wheels[0].slipRatio + v.state().wheels[1].slipRatio) / 2; }},
        Row{"latG", [](const lcd::Vehicle& v) { return std::abs(v.state().lateralG); }},
        Row{"steerDeg", [](const lcd::Vehicle& v) { return 0.2 * v.lock() / kDegree * v.car().chassis.steeringRatio; }},
        Row{"oversteer", [](const lcd::Vehicle& v) { return (std::abs(angle(v, 2)) + std::abs(angle(v, 3)) - std::abs(angle(v, 0)) - std::abs(angle(v, 1))) / 2; }},
        Row{"frontSlipAngleMax", [](const lcd::Vehicle& v) { return std::max(std::abs(angle(v, 0)), std::abs(angle(v, 1))); }},
        Row{"frontSlipAngleAvg", [](const lcd::Vehicle& v) { return (angle(v, 0) + angle(v, 1)) / 2; }},
        Row{"rearSlipAngleMax", [](const lcd::Vehicle& v) { return std::max(std::abs(angle(v, 2)), std::abs(angle(v, 3))); }},
        Row{"rearSlipAngleAvg", [](const lcd::Vehicle& v) { return (angle(v, 2) + angle(v, 3)) / 2; }},
        Row{"rearSpeedRatio", [](const lcd::Vehicle& v) { const auto& w = v.state().wheels; return (w[2].spin + w[3].spin) / (w[0].spin + w[1].spin); }},
        Row{"leftLoadShare", [](const lcd::Vehicle& v) { const auto& w = v.state().wheels; return w[0].load / (w[0].load + w[1].load); }},
        Row{"rightLoadShare", [](const lcd::Vehicle& v) { const auto& w = v.state().wheels; return w[1].load / (w[0].load + w[1].load); }},
    };
    CHECK(rows.size() == lcd::kControlInputs);
    for (const Row& row : rows) {
        CAPTURE(row.name);
        Drive drive(carWith(std::string(R"({"diffLockNm":[{"input":")") + row.name +
                            R"(","combine":"add","lut":[[-10000,0],[10000,20000]],"min":0,"max":20000}]})"));
        const lcd::DriverInput input{.throttle = 0.4, .brake = 0.15, .steer = 0.2};
        drive.go(1.5, input);
        const double wanted = row.value(drive.vehicle) + 10000.0;
        drive.vehicle.step(input);
        CHECK(drive.vehicle.state().drive.locking == Approx(wanted).epsilon(1e-9));
    }
}

TEST_CASE("own systems: the lock, the brakes' share and the garage's part in both") {
    Drive drive(carWith(constant("diffLockNm", 90)));
    drive.go(0.1, {.throttle = 0.5});
    CHECK(drive.vehicle.state().drive.locking == Approx(90.0));
    // The garage's click on the preload
    lcd::CarData clicked = drive.vehicle.car();
    clicked.differential.preload += 15.0;
    drive.vehicle.changeCar(clicked);
    drive.go(0.1, {.throttle = 0.5});
    CHECK(drive.vehicle.state().drive.locking == Approx(105.0));

    Drive braked(carWith(constant("frontBrakeShare", 0.71)));
    braked.go(0.1, {.brake = 0.5});
    CHECK(braked.vehicle.state().drive.brakeShare == Approx(0.71));
    braked.vehicle.setup.brakeShareSteps = 2.0;
    braked.go(0.1, {.brake = 0.5});
    CHECK(braked.vehicle.state().drive.brakeShare == Approx(0.71 + 2.0 * braked.vehicle.car().brakes.shareStep));
    // Never more than all of it
    Drive all(carWith(constant("frontBrakeShare", 3)));
    all.go(0.1, {.brake = 0.5});
    CHECK(all.vehicle.state().drive.brakeShare == 1.0);
}

TEST_CASE("own systems: controls below nothing, with the front wheels in the air, and of a car that drives all four") {
    Drive less(carWith(constant("diffLockNm", -50)));
    less.go(0.1, {.throttle = 0.5});
    CHECK(less.vehicle.state().drive.locking == 0.0);
    Drive none(carWith(constant("frontBrakeShare", -1)));
    none.go(0.1, {.brake = 0.5});
    CHECK(none.vehicle.state().drive.brakeShare == 0.0);

    const std::string by = R"({"diffLockNm":[{"input":")";
    const std::string plus10 = R"(","combine":"add","lut":[[-1000,-990],[1000,1010]],"min":0,"max":1000}]})";
    Drive flying(carWith(by + "leftLoadShare" + plus10));
    flying.vehicle.state().wheels[0].load = flying.vehicle.state().wheels[1].load = 0.0;
    flying.vehicle.step({});
    CHECK(flying.vehicle.state().drive.locking == Approx(10.5));
    Drive standing(carWith(by + "rearSpeedRatio" + plus10));
    standing.vehicle.state().wheels[0].spin = standing.vehicle.state().wheels[1].spin = 0.0;
    standing.vehicle.step({});
    CHECK(standing.vehicle.state().drive.locking == Approx(10.0));

    for (const char* input : {"slipRatioMax", "slipRatioAvg"}) {
        CAPTURE(input);
        Drive all(lcd::changedCar("nissan-r32-jtcc",
                                  R"({"format":1,"profile":{"config":{"differential":{"settings":{"power":0,"coast":0,"preload":0}}}},"desktop":)" +
                                      by + input + R"(","combine":"add","lut":[[-1,0],[1,2000]],"min":0,"max":2000}]}})"));
        all.go(0.5, {.throttle = 0.6});
        auto& wheels = all.vehicle.state().wheels;
        for (std::size_t i = 0; i < 4; i++)
            wheels[i].slipRatio = std::array{0.09, 0.02, 0.03, 0.04}[i];
        all.vehicle.step({.throttle = 0.6});
        CHECK(all.vehicle.state().drive.locking == Approx(std::string(input) == "slipRatioMax" ? 1090.0 : 1045.0));
    }
}

TEST_CASE("own systems: the rear wheels steer, one of them brakes, and toe turns both inwards") {
    const lcd::DriverInput coast;
    Drive plain(carWith("{}"));
    plain.go(0.5, coast);
    const auto headingAfter = [&](const char* name, double value) {
        Drive drive(carWith(constant(name, value)));
        drive.go(0.5, coast);
        return drive.vehicle.state().turning.y;
    };
    // To the right, so the car's tail goes right and its nose left (positive)
    Drive steered(carWith(constant("rearSteerDeg", 1)));
    steered.vehicle.step(coast);
    Drive still(carWith("{}"));
    still.vehicle.step(coast);
    for (std::size_t i : {2U, 3U})
        CHECK(steered.vehicle.state().wheels[i].steer - still.vehicle.state().wheels[i].steer == Approx(-kDegree).epsilon(0.02));
    for (std::size_t i : {0U, 1U})
        CHECK(steered.vehicle.state().wheels[i].steer == Approx(still.vehicle.state().wheels[i].steer).epsilon(0.01));
    CHECK(headingAfter("rearSteerDeg", 1) > 0.02);
    CHECK(headingAfter("rearSteerDeg", -1) < -0.02);
    // More than any car's is held
    Drive wild(carWith(constant("rearSteerDeg", 90)));
    wild.vehicle.step(coast);
    CHECK(wild.vehicle.state().wheels[2].steer == Approx(-15.0 * kDegree).epsilon(0.02));

    // The right rear wheel brakes: to the right
    CHECK(headingAfter("turningBrakeNm", 400) < -0.005);
    CHECK(headingAfter("turningBrakeNm", -400) > 0.005);
    Drive braked(carWith(constant("turningBrakeNm", 400)));
    braked.vehicle.step(coast);
    CHECK(braked.vehicle.state().wheels[3].brakeTorque - braked.vehicle.state().wheels[2].brakeTorque == Approx(400.0).epsilon(0.02));

    Drive toed(carWith(R"({"toeDeg":{"front":0.5,"rear":1}})"));
    toed.vehicle.step(coast);
    const auto& with = toed.vehicle.state().wheels;
    const auto& without = still.vehicle.state().wheels;
    // Inwards is to the right for a left wheel
    CHECK(with[0].steer - without[0].steer == Approx(-0.5 * kDegree).epsilon(0.05));
    CHECK(with[1].steer - without[1].steer == Approx(0.5 * kDegree).epsilon(0.05));
    CHECK(with[2].steer - without[2].steer == Approx(-kDegree).epsilon(0.05));
    CHECK(with[3].steer - without[3].steer == Approx(kDegree).epsilon(0.05));
}

TEST_CASE("own systems: a car that is put down starts its controls anew") {
    Drive drive(carWith(R"({"diffLockNm":[{"input":"throttle","combine":"add","lut":[[0,0],[1,100]],"min":0,"max":100,"filterS":5}]})"));
    drive.go(1.0, {.throttle = 1.0});
    CHECK(drive.vehicle.state().drive.locking == Approx(100.0));
    drive.go(0.5, {.throttle = 0.0});
    CHECK(drive.vehicle.state().drive.locking == Approx(100.0 * std::exp(-0.1)).epsilon(0.001));
    drive.vehicle.place({0.0, 0.0}, 0.0, 25.0);
    CHECK(drive.vehicle.state().drive.locking == 0.0);
    drive.vehicle.step({.throttle = 0.3});
    CHECK(drive.vehicle.state().drive.locking == Approx(30.0));
}

TEST_CASE("handling probe") {
    const char* model = std::getenv("LCD_HANDLING_CAR");
    if (!model)
        return;
    const std::filesystem::path repository = LCD_REPOSITORY;
    const lcd::Track track(lcd::loadTrack(repository / "test-content/tracks/test_pad/track_data.json"));
    const lcd::CarData data = lcd::carOfModel(model).value();
    const char* preset = std::getenv("LCD_HANDLING_PRESET");
    const char* level = std::getenv("LCD_HANDLING_TC");
    const char* driver = std::getenv("LCD_HANDLING_DRIVER");
    const bool firmly = driver && std::string(driver) == "firmly";
    const bool catches = firmly || (driver && std::string(driver) == "catches");
    const bool holds = catches || (driver && std::string(driver) == "holds");
    for (const bool braking : {true, false}) {
        int spins = 0;
        int tried = 0;
        double slides = 0.0;
        std::string where;
        for (const double speed : {100.0, 160.0})
            for (const double pedal : braking ? std::array{0.25, 0.6} : std::array{0.5, 1.0})
                for (const double aim : {0.6, 0.75, 0.9}) {
                    lcd::FlatGround ground{0.0};
                    lcd::DrivenCar car(data, track, &ground);
                    if (preset && std::string(preset) == "pro") {
                        car.aids = data.pro;
                        car.onPro = true;
                    }
                    if (level)
                        car.aids.traction = std::atoi(level);
                    if (tried == 0)
                        std::printf("%s TC%d ABS%d: ", braking ? "braking " : "throttle", int(car.aids.traction), int(car.aids.abs));
                    car.toPlace(100.0, speed / 3.6);
                    double steer = 0.0;
                    double counter = 0.0;
                    std::array<double, 100> seen{}; // the slide, 0.2 s long
                    double most = 0.0;
                    tried++;
                    const char* on = std::getenv("LCD_HANDLING_TRACE");
                    for (int i = 0; i < 4000; i++) {
                        const double t = i * 0.002;
                        const lcd::VehicleState& now = car.vehicle().state();
                        const double kmh = car.vehicle().speed() * 3.6;
                        if (t < 5.0 || holds)
                            steer += std::clamp((aim - std::abs(now.lateralG)) * 0.4, -0.12, 0.12) * 0.002;
                        const double hold = std::clamp(0.12 + (speed - kmh) * 0.08, 0.0, 0.6);
                        lcd::PlayerInput input;
                        input.throttle = t < 5.0 ? hold : braking ? 0.0 : pedal;
                        input.brake = t >= 5.0 && braking ? pedal : 0.0;
                        if (catches) {
                            const double late = seen[static_cast<std::size_t>(i) % seen.size()];
                            const double wanted = std::copysign(std::max(0.0, std::abs(late) - 1.5) / (firmly ? 15.0 : 30.0), late);
                            counter += std::clamp(wanted - counter, firmly ? -0.004 : -0.002, firmly ? 0.004 : 0.002);
                        }
                        input.steer = steer - counter;
                        input.steeringWheel = true;
                        car.drive(0.002, input);
                        const double side = std::atan2(car.place().sideways, car.place().forwards) / kDegree;
                        seen[static_cast<std::size_t>(i) % seen.size()] = side;
                        most = std::max(most, std::abs(side));
                        if (on && t > 4.9 && i % 25 == 0)
                            {
                            std::printf("\n   %.2f s %3.0f km/h gear %d %5.2f g slide %5.1f steer %5.2f front %5.2f cut %.2f |", t, kmh, now.drive.gear, now.lateralG, side, steer, now.wheels[0].steer / kDegree, car.electronics().traction());
                            for (const lcd::VehicleWheel& w : now.wheels)
                                std::printf(" %5.0f N %5.1f deg %5.2f mu %5.2f %5.2f |", w.load, w.slipAngle / kDegree, w.slipRatio, w.forceAlong / std::max(1.0, w.load), w.forceSideways / std::max(1.0, w.load));
                        }
                        if (std::abs(side) > 30.0 && kmh > 15.0) {
                            spins++;
                            char text[64];
                            std::snprintf(text, sizeof text, " %.0f/%.2f/%.2fg", speed, pedal, aim);
                            where += text;
                            break;
                        }
                    }
                    slides += most;
                }
        std::printf("spins %d of %d, most slide on average %.1f%s\n", spins, tried, slides / tried, where.c_str());
    }
}
