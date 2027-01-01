// How this version's cars are told to physics V4 (`CarData::v4Registration`), against what upstream's
// `serializeCarConfigEnvelopeJson` writes for them: the models by their envelope
// (tests/v4_cars_reference.json), a changed car by its physics file on its model
// (tests/v4_mod_envelopes_reference.json, from `tools/v4-mod-envelopes-reference.ts`).
// LCD_V4_MOD_ENVELOPES=FILE compares another set (the tool with MODS=...), such as the player's own cars.
// Each is then spawned on V4 and driven a little.
#include "content/car_file.hpp"
#include "sim/vehicle.hpp"
#include "tests/v4_reference.hpp"
#include "v4/own_controls.hpp"
#include "v4/spawn.hpp"
#include "v4/vehicle_link.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

namespace {

using namespace lcd;
using namespace lcd::v4test;

/// Upstream's flat world ground: level road at 0, in no layer
class LevelRoad : public Ground {
public:
    bool at(GroundPoint /*place*/, double from, GroundHit& hit) override {
        if (0.0 > from)
            return false;
        hit.height = 0.0;
        hit.normal = {0.0, 1.0, 0.0};
        hit.surface = Surface::Road;
        hit.traits = kUsualSurfaces[Surface::Road];
        hit.grip = hit.traits.grip;
        hit.layer = 65535; // upstream's LAYER_NONE
        return true;
    }
    bool smooth() const override { return true; }
};

/// Spawned by the world's way and driven 4 s at full throttle, then braked: it must stay on its wheels and
/// finite
void drives(const std::string& registration) {
    LevelRoad road;
    v4::SpawnInputs inputs;
    inputs.car = v4::readRegisteredCar(Json::parse(registration));
    inputs.tyres.compound = v4::CompoundSlot::Soft;
    v4::VehiclePhysics car = v4::spawnCar(inputs, road).vehicle;
    car.autoShift = true;
    car.autoClutch = true;
    for (int i = 0; i < 3000; ++i) {
        v4::VehicleInputs hands;
        hands.throttle = i < 2000 ? 1.0 : 0.0;
        hands.brake = i < 2000 ? 0.0 : 1.0;
        car.step(0.002, hands, v4::VehicleEnv::onGround(road));
        car.ffbSubframeLen = 0;
    }
    CHECK(std::isfinite(car.position.x));
    CHECK(std::isfinite(std::hypot(car.velocity.x, car.velocity.z)));
    CHECK(car.position.y > -0.5);
    CHECK(car.position.y < 2.0);
    CHECK(std::hypot(car.position.x, car.position.z) > 20.0);
}

/// Upstream's envelope with what the port adds from the physics file's `desktop` part: its toe in the garage,
/// its stability control's brakes in the differential, and the plates' preload 0 under a lock of its own
Json withOwnParts(Json envelope, const Json& file) {
    const auto own = file.find("desktop");
    if (own == file.end())
        return envelope;
    if (own->contains("toeDeg"))
        envelope["garage"]["static_toe_deg"] =
            Json::array({own->at("toeDeg").at("front"), own->at("toeDeg").at("rear")});
    if (own->contains("brakeLock"))
        envelope["config"]["differential"]["brakeLock"] = own->at("brakeLock");
    if (own->contains("diffLockNm"))
        envelope["config"]["differential"]["settings"]["preload"] = 0.0;
    return envelope;
}

} // namespace

TEST_CASE("physics V4: the models are registered by upstream's envelopes") {
    const Json cars = readReference("v4_cars_reference.json").at("cars");
    for (const auto& [id, envelope] : cars.items()) {
        CAPTURE(id);
        const CarData car = ownCar(id);
        REQUIRE(car.v4Registration != nullptr);
        CHECK(Json::parse(*car.v4Registration) == envelope);
        drives(*car.v4Registration);
    }
}

TEST_CASE("physics V4: a changed car is registered as upstream registers it") {
    const char* other = std::getenv("LCD_V4_MOD_ENVELOPES");
    Json all;
    if (other != nullptr) {
        std::ifstream in(other);
        REQUIRE(in);
        all = Json::parse(in);
    } else {
        all = readReference("v4_mod_envelopes_reference.json");
    }
    REQUIRE(!all.at("cars").empty());
    for (const auto& [id, entry] : all.at("cars").items()) {
        CAPTURE(id);
        const CarData car =
            changedCar(entry.at("base").get<std::string>(), entry.at("physics").get<std::string>());
        REQUIRE(car.v4Registration != nullptr);
        const Json ours = Json::parse(*car.v4Registration);
        const Json want =
            withOwnParts(entry.at("envelope"), Json::parse(entry.at("physics").get<std::string>()));
        CHECK(ours.at("garage") == want.at("garage"));
        CHECK(ours.at("fuel") == want.at("fuel"));
        CHECK(ours.value("tyreConstruction", Json()) == want.value("tyreConstruction", Json()));
        CHECK_FALSE(ours.contains("carId"));
        CHECK(Json::diff(ours.at("config"), want.at("config")).dump() == "[]");
        drives(*car.v4Registration);
    }
}

TEST_CASE("physics V4: a changed car keeps its model's toe and differential in its garage tables") {
    // A physics file can't change the toe (nor can upstream's): the LC-LMDH's and the LC25's are their
    // model's
    const std::string physics = R"({"format": 1, "profile": {"steerRatio": 11}})";
    for (const char* model : {"lc-lmdh", "lc25"}) {
        CAPTURE(model);
        REQUIRE(physicsFileProblems(model, physics).empty());
        const CarData car = changedCar(model, physics);
        REQUIRE(car.v4Registration != nullptr);
        const Json ours = Json::parse(*car.v4Registration);
        const Json envelope = readReference("v4_cars_reference.json").at("cars").at(model);
        CHECK(ours.at("garage") == envelope.at("garage"));
        CHECK(ours.value("tyreConstruction", Json()) ==
              (std::string(model) == "lc25" ? Json("f1Slick") : Json()));
    }
}

namespace {

/// The car spawned on level road with `setup`, after 6 s at full throttle
v4::VehiclePhysics pushed(const CarData& data, const v4::ChassisSetup& setup,
                          v4::OwnControls* own = nullptr) {
    LevelRoad road;
    v4::SpawnInputs inputs;
    inputs.car = v4::readRegisteredCar(Json::parse(*data.v4Registration));
    inputs.tyres.compound = v4::CompoundSlot::Soft;
    inputs.setup = setup;
    v4::VehiclePhysics car = v4::spawnCar(inputs, road).vehicle;
    car.autoShift = true;
    car.autoClutch = true;
    for (int i = 0; i < 3000; ++i) {
        v4::VehicleInputs hands;
        hands.throttle = 1.0;
        if (own != nullptr) {
            // As the program's link: the toe offsets set anew each step (from the damage), then the rear
            // steering
            car.damageToeRad = {};
            own->step(car, hands, 0.002);
            own->applyRearSteer(car);
        }
        car.step(0.002, hands, v4::VehicleEnv::onGround(road));
        car.ffbSubframeLen = 0;
    }
    return car;
}

} // namespace

TEST_CASE("physics V4: the garage's wing clicks turn the wings of a car with a map of ride heights") {
    // The port's own: upstream's V4 trims only a 4D map, so the R33's wings stood still
    const CarData r33 = ownCar("nissan-r33-jgtc");
    v4::ChassisSetup more;
    more.frontWingClicks = 4.0;
    more.rearWingClicks = 4.0;
    const v4::VehiclePhysics plain = pushed(r33, {});
    const v4::VehiclePhysics steeper = pushed(r33, more);
    CAPTURE(plain.telemetry.downforceN);
    CAPTURE(steeper.telemetry.downforceN);
    CHECK(steeper.telemetry.downforceN > plain.telemetry.downforceN * 1.02);
    CHECK(steeper.telemetry.speedKmh < plain.telemetry.speedKmh);
}

TEST_CASE("physics V4: a converted car's own differential lock and brake share") {
    const std::string physics = R"({"format": 1, "profile": {}, "desktop": {
        "diffLockNm": [{"input": "gear", "combine": "add", "lut": [[1, 100], [2, 200], [3, 300]], "min": 0,
                        "max": 10000, "filterS": 0.0}],
        "frontBrakeShare": [{"input": "speedKmh", "combine": "add", "lut": [[0, 0.6], [100, 0.8]], "min": 0, "max": 1,
                             "filterS": 0.0}],
        "brakeLock": {"power": {"torqueNm": 250, "deadZone": 0.02, "fullSpin": 0.15},
                      "coast": {"torqueNm": 300, "deadZone": 0.05, "fullSpin": 0.2}},
        "toeDeg": {"front": -0.05, "rear": 0.2}}})";
    REQUIRE(physicsFileProblems("vw-scirocco-gtx", physics).empty());
    const CarData car = changedCar("vw-scirocco-gtx", physics);
    REQUIRE(car.v4Registration != nullptr);
    const Json registered = Json::parse(*car.v4Registration);
    CHECK(registered.at("garage").at("static_toe_deg") == Json::array({-0.05, 0.2}));
    CHECK(registered.at("config").at("differential").at("brakeLock").at("coast").at("torqueNm") == 300);
    CHECK(registered.at("config").at("differential").at("settings").at("preload") == 0.0);
    v4::OwnControls own(car.controls, car.chassis.steeringRatio);
    REQUIRE(own.any());
    CHECK(own.missing().empty());
    const v4::VehiclePhysics driven = pushed(car, {}, &own);
    CAPTURE(driven.gear);
    REQUIRE(driven.gear >= 2);
    const double gear = static_cast<double>(std::min(driven.gear, 3));
    CHECK(driven.config.differential.settings.preload == doctest::Approx(100.0 * gear));
    const double speed = driven.velocity.length() * 3.6;
    CHECK(driven.brakeBias() ==
          doctest::Approx(std::clamp(0.6 + 0.2 * speed / 100.0, 0.0, 0.8)).epsilon(0.01));
    // One wheel braked to turn: V4 can't
    const std::string braked =
        R"({"format": 1, "profile": {}, "desktop": {"turningBrakeNm": [{"input": "speedKmh", "combine": "add",
           "lut": [[0, 100], [100, 0]], "min": -500, "max": 500, "filterS": 0.0}]}})";
    const CarData turning = changedCar("vw-scirocco-gtx", braked);
    const v4::OwnControls without(turning.controls, turning.chassis.steeringRatio);
    CHECK_FALSE(without.any());
    CHECK(without.missing() == std::vector<std::string>{"turningBrakeNm"});
}

TEST_CASE("physics V4: a converted car's own rear steering turns it as on V3") {
    const auto rearSteered = [](double degrees) {
        const std::string physics =
            R"({"format": 1, "profile": {}, "desktop": {"rearSteerDeg": [{"input": "none",
           "combine": "add", "lut": [[0, )" +
            std::to_string(degrees) + R"(]], "min": -5, "max": 5, "filterS": 0.0}]}})";
        REQUIRE(physicsFileProblems("vw-scirocco-gtx", physics).empty());
        return changedCar("vw-scirocco-gtx", physics);
    };
    const CarData right = rearSteered(2.0);
    const CarData left = rearSteered(-2.0);
    v4::OwnControls rightControls(right.controls, right.chassis.steeringRatio);
    v4::OwnControls leftControls(left.controls, left.chassis.steeringRatio);
    REQUIRE(rightControls.any());
    CHECK(rightControls.missing().empty());
    const v4::VehiclePhysics toRight = pushed(right, {}, &rightControls);
    const v4::VehiclePhysics toLeft = pushed(left, {}, &leftControls);
    CHECK(rightControls.rearSteerRad() == doctest::Approx(2.0 * 3.141592653589793 / 180.0));
    // Both rear wheels turned one way, as V3's `steer -= rearSteer`
    CHECK(toRight.wheels[2].steerRad == doctest::Approx(toRight.wheels[3].steerRad).epsilon(0.2));
    CHECK(toRight.wheels[2].steerRad < 0.0);
    CHECK(toLeft.wheels[2].steerRad > 0.0);
    // And the car goes round the other way
    CAPTURE(toRight.position.x);
    CAPTURE(toLeft.position.x);
    CHECK(toRight.position.x * toLeft.position.x < 0.0);
    CHECK(std::abs(toRight.position.x) > 5.0);
}

TEST_CASE("physics V4: the program's vehicle drives on V4 and reads its state") {
    // What `--physics v4` does to the player's car: `Vehicle` hands its steps to V4 and reads the state back
    const CarData data = ownCar("lc-gt3");
    LevelRoad road;
    Vehicle car(data, road, data.fitted[0]);
    std::unique_ptr<OtherPhysics> physics = v4::v4PhysicsFor(data);
    REQUIRE(physics != nullptr);
    car.usePhysics(std::move(physics));
    car.place({0.0, 0.0}, 0.0);
    double load = 0.0;
    for (const VehicleWheel& wheel : car.state().wheels)
        load += wheel.load;
    // At rest on its springs: the wheels carry the car
    CHECK(load > 9.0 * 1100.0);
    CHECK(load < 10.5 * 1500.0);
    CHECK(car.state().position.y > 0.0);
    DriverInput input;
    input.throttle = 1.0;
    car.setup.automaticGearbox = true;
    car.setup.automaticClutch = true;
    for (int i = 0; i < 3000; ++i)
        car.step(input);
    const VehicleState& s = car.state();
    const double speed = std::hypot(s.velocity.x, s.velocity.z);
    CAPTURE(speed);
    CHECK(speed > 25.0);
    CHECK(s.drive.gear >= 2);
    CHECK(std::hypot(s.position.x, s.position.z) > 50.0);
    CHECK(s.drive.engineSpeed > 0.0);
    CHECK(s.wheels[2].spin > 0.0);
    // A car without a registration stays on V3
    CarData bare = data;
    bare.v4Registration.reset();
    CHECK(v4::v4PhysicsFor(bare) == nullptr);
}

namespace {

/// The program's vehicle on level road, on V4 (`v4`) or V3, after `steps` of `input`
Vehicle drivenBy(const CarData& data, bool v4, const DriverInput& input, int steps,
                 const lcd::ChassisSetup* setup = nullptr, bool player = true) {
    static LevelRoad road;
    Vehicle car(data, road, data.fitted[0]);
    if (v4) {
        std::unique_ptr<OtherPhysics> physics = v4::v4PhysicsFor(data, player);
        REQUIRE(physics != nullptr);
        car.usePhysics(std::move(physics));
    }
    if (setup != nullptr)
        car.setGarage(*setup, AeroPackage::Balanced);
    car.setup.automaticGearbox = true;
    car.setup.automaticClutch = true;
    car.place({0.0, 0.0}, 0.0, 25.0);
    for (int i = 0; i < steps; ++i)
        car.step(input);
    return car;
}

} // namespace

TEST_CASE("physics V4: the wheel's pull in a steady corner, as V3's") {
    // What the force feedback reads (`SteeringPull`): the same way round on both physics, of a like size
    const CarData data = ownCar("lc-gt3");
    for (const double steer : {0.05, -0.05}) {
        CAPTURE(steer);
        DriverInput input;
        input.throttle = 0.3;
        input.steer = steer;
        const Vehicle v3 = drivenBy(data, false, input, 1500);
        const Vehicle v4 = drivenBy(data, true, input, 1500);
        const double ours = v3.state().steering.mean;
        const double theirs = v4.state().steering.mean;
        CAPTURE(ours);
        CAPTURE(theirs);
        CHECK(ours * theirs > 0.0);
        CHECK(std::abs(theirs) > std::abs(ours) / 4.0);
        CHECK(std::abs(theirs) < std::abs(ours) * 4.0);
        CHECK(std::abs(theirs) <= 1.0);
        // And the car goes round the same way
        CHECK(v3.state().position.x * v4.state().position.x > 0.0);
    }
}

TEST_CASE("physics V4: the garage reaches the car through the program's vehicle") {
    const CarData data = ownCar("amg-gt3");
    DriverInput input;
    input.throttle = 1.0;
    const Vehicle plain = drivenBy(data, true, input, 2000);
    lcd::ChassisSetup steeper;
    steeper[ChassisField::FrontWingClicks] = 6.0;
    steeper[ChassisField::RearWingClicks] = 6.0;
    const Vehicle winged = drivenBy(data, true, input, 2000, &steeper);
    CAPTURE(plain.state().air.downforce);
    CAPTURE(winged.state().air.downforce);
    CHECK(winged.state().air.downforce > plain.state().air.downforce * 1.02);
}

TEST_CASE("physics V4: the others' cars drive in less detail, as upstream's world drives them") {
    const CarData data = ownCar("lc-gt3");
    DriverInput input;
    input.throttle = 1.0;
    const auto timed = [&](bool player) {
        const auto from = std::chrono::steady_clock::now();
        const Vehicle car = drivenBy(data, true, input, 2000, nullptr, player);
        const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - from).count();
        CHECK(std::hypot(car.state().velocity.x, car.state().velocity.z) > 20.0);
        return seconds;
    };
    const double own = timed(true);
    const double other = timed(false);
    MESSAGE("4 s driven: the player's " << own << " s, another's " << other << " s");
    CHECK(other < own * 0.85);
}

TEST_CASE("physics V4: the program's flaps open V4's wing") {
    // Without a lap to follow the flaps may open anywhere (`Vehicle::findsLap`): pressed at full throttle,
    // they cut the drag
    const CarData data = ownCar("lc25");
    REQUIRE(data.aero.flaps);
    DriverInput input;
    input.throttle = 1.0;
    Vehicle shut = drivenBy(data, true, input, 1500);
    Vehicle opened = drivenBy(data, true, input, 1400);
    input.flaps = true;
    opened.step(input);
    input.flaps = false;
    for (int i = 0; i < 99; ++i) {
        opened.step(input);
        shut.step(input);
    }
    shut.step(input);
    CAPTURE(shut.state().air.drag);
    CAPTURE(opened.state().air.drag);
    CAPTURE(opened.state().flaps.open);
    CHECK(opened.state().flaps.open > 0.5);
    CHECK(opened.state().air.drag < shut.state().air.drag * 0.95);
}

TEST_CASE("physics V4: the battery as the program reads it, drawn and filled") {
    for (const char* model : {"lc-lmdh", "lc26"}) {
        CAPTURE(model);
        const CarData data = ownCar(model);
        REQUIRE(data.hybrid);
        const double full = data.hybrid->capacity;
        DriverInput input;
        input.throttle = 1.0;
        Vehicle car = drivenBy(data, true, input, 5000);
        const double drawn = car.state().drive.battery;
        CAPTURE(drawn / full);
        CHECK(drawn < full * 0.99);
        CHECK(drawn >= 0.0);
        // Filled in the pits: V4's own follows from the next step
        car.chargeBattery();
        car.step(input);
        CAPTURE(car.state().drive.battery / full);
        CHECK(car.state().drive.battery > drawn);
        CHECK(car.state().drive.battery > full * 0.98);
    }
}

TEST_CASE("physics V4: a car carried along the pit lane drives on at that speed") {
    const CarData data = ownCar("lc-gt3");
    DriverInput input;
    Vehicle car = drivenBy(data, true, input, 500);
    car.carry({0.0, 30.0}, 0.0, 16.0);
    input.throttle = 0.2;
    car.step(input);
    const VehicleState& s = car.state();
    CAPTURE(s.velocity.z);
    CHECK(s.velocity.z > 15.0);
    for (const VehicleWheel& wheel : s.wheels) {
        CAPTURE(wheel.spin * wheel.rollingRadius);
        CHECK(std::abs(wheel.spin * wheel.rollingRadius - 16.0) < 1.5);
    }
    CHECK(car.engineRpm() > 2500.0);
}
