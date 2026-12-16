#include "content/car_file.hpp"
#include "content/track_file.hpp"
#include "sim/track_ground.hpp"
#include "sim/vehicle.hpp"
#include "vehicle_fields.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <limits>
#include <map>
#include <numbers>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// Drives the car with the inputs that the web version was recorded with, and compares all that the two have
// in common after each step. The recordings aren't in git: `tools/trace-recorder` makes them.

namespace {

using lcd::Vehicle;

const std::filesystem::path kRepository = LCD_REPOSITORY;

/// What varies in a recording and isn't compared, with why not
bool isLeftOut(std::string_view name) {
    constexpr auto kCopies = std::to_array<std::string_view>(
        {// Copies of fields that are compared
         "vehicle.modelPosition.", "vehicle.prevVelocity.", "vehicle.wallPrev", "vehicle.lastCmdSteerRad",
         "vehicle.cmdSteerRateRadS", "vehicle.lastIceDriveNm", "vehicle.lastMotorDriveNm",
         "vehicle.iceArbPlate", "telemetry.clutch", "telemetry.downforceN", "telemetry.dragN",
         "telemetry.aeroHeight", "telemetry.AERO_BALANCE", "telemetry.LSD_LOCKING_TORQUE",
         // Sums over the parts of a step, and since the steering was last read
         "vehicle.stepIcePowerSumW", "vehicle.stepShaftPowerSumW", "vehicle.stepPowerSamples", "vehicle.ffbS",
         // A clock and caches for the computer drivers' cars
         "vehicle.aiStepTick", "vehicle.rearKinKey",
         // For parts that aren't ported: the driver's display, hybrid drive and moving wings
         "vehicle.diffActivePhase", "vehicle.lastStepTimeS", "vehicle.trackProgress", "vehicle.lapFromLine",
         "vehicle.flapsLowGrip", "vehicle.pitEvPrevKmh",
         // What the recorder and the whole car add
         "input.", "sim."});
    return std::ranges::any_of(kCopies, [&](std::string_view start) { return name.starts_with(start); }) ||
           // Where the ground was last looked up, which is always now
           name.find(".groundRef") != std::string_view::npos;
}

struct Comparison {
    std::size_t index;
    const std::string* name;
    const Read* read;
    bool differs = false;
};

/// Steps `vehicle` along the recording, from its first row
void follow(Trace& trace, Vehicle& vehicle, const std::function<void(Trace&, Vehicle&)>& atStart = {}) {
    std::vector<Comparison> compared;
    std::array<std::size_t, 4> surfaces{};
    for (std::size_t i = 0; i < trace.names.size(); i++) {
        const std::string& name = trace.names[i];
        if (const auto found = fields().find(name); found != fields().end())
            compared.push_back({i, &found->first, &found->second});
        else if (name.ends_with(".ground.surface"))
            surfaces[name.substr(6, 2) == "LF"   ? 0
                     : name.substr(6, 2) == "RF" ? 1
                     : name.substr(6, 2) == "LR" ? 2
                                                 : 3] = i;
        else if (trace.varies(i))
            CHECK_MESSAGE(isLeftOut(name), name, " varies and isn't compared");
    }
    REQUIRE(compared.size() > 450);

    std::map<std::string, std::size_t> inputs;
    for (const std::string name :
         {"throttle", "brake", "steer", "ignitionCut", "clutch", "handbrake", "brakeWheelScale[0]",
          "brakeWheelScale[1]", "brakeWheelScale[2]", "brakeWheelScale[3]"})
        inputs[name] = trace.at("input." + name);
    const auto input = [&](const std::string& name, double usual) {
        const double value = trace.row[inputs.at(name)];
        return std::isnan(value) ? usual : value;
    };

    std::size_t different = 0;
    for (std::size_t r = 0; r < trace.rows; r++) {
        trace.next();
        if (r == 0) {
            if (atStart)
                atStart(trace, vehicle);
        } else {
            vehicle.step({.throttle = input("throttle", 0.0),
                          .brake = input("brake", 0.0),
                          .clutch = input("clutch", 0.0),
                          .handbrake = input("handbrake", 0.0),
                          .steer = input("steer", 0.0),
                          .ignition = input("ignitionCut", 1.0),
                          .brakes = {input("brakeWheelScale[0]", 1.0), input("brakeWheelScale[1]", 1.0),
                                     input("brakeWheelScale[2]", 1.0), input("brakeWheelScale[3]", 1.0)}});
        }
        for (Comparison& one : compared) {
            if (one.differs)
                continue;
            const double ours = (*one.read)(vehicle);
            const double theirs = trace.row[one.index];
            if (agree(ours, theirs))
                continue;
            one.differs = true;
            different++;
            if (different <= 25)
                FAIL_CHECK("row " << r << ", " << *one.name << ": " << doctest::toString(ours) << ", not "
                                  << doctest::toString(theirs) << ", off by " << ours - theirs);
        }
        for (std::size_t w = 0; w < surfaces.size(); w++) {
            const std::string& theirs = trace.strings[static_cast<std::size_t>(trace.row[surfaces[w]])];
            const auto ours = static_cast<std::size_t>(vehicle.state().wheels[w].ground.surface);
            REQUIRE_MESSAGE(theirs == kSurfaceNames[ours], "row ", r);
        }
    }
    CHECK(different == 0);
    CHECK(vehicle.isSane());
}

std::filesystem::path recording(const std::string& name) {
    return kRepository / "native/traces" / (name + ".lctrace");
}
/// False, with a message, when it hasn't been made
bool isThere(const std::string& name) {
    const bool there = std::filesystem::exists(recording(name));
    if (!there)
        MESSAGE("not checked: there is no " << recording(name).string());
    return there;
}

lcd::CarData bonneville() {
    const std::optional<lcd::CarData> car = lcd::carOfModel(
        kRepository / "test-content/cars/pontiac-bonneville-1958/cars/bonneville-58/bonneville-58.glb");
    REQUIRE(car);
    return *car;
}

/// On level ground in sea-level air, as the recorder's bare vehicle
void followOnFlat(const std::string& name, double kmh,
                  const std::function<void(Trace&, Vehicle&)>& atStart = {}) {
    if (!isThere(name))
        return;
    Trace trace(recording(name));
    lcd::FlatGround ground;
    Vehicle vehicle(bonneville(), ground, 0);
    vehicle.surroundings.airDensity = 1.225;
    vehicle.place({0.0, 0.0}, 0.0, kmh / 3.6);
    follow(trace, vehicle, atStart);
}

} // namespace

TEST_CASE("a car let go over the ground settles as in the web version") {
    followOnFlat("drop", 0.0, [](Trace&, Vehicle& v) { v.state().position.y += 0.05; });
}

TEST_CASE("a car drives off, brakes and corners as in the web version") {
    SUBCASE("from a standstill, with all its gears") {
        followOnFlat("launch", 0.0);
    }
    SUBCASE("to a halt") {
        followOnFlat("braking", 120.0);
    }
    SUBCASE("round a bend") {
        followOnFlat("corner", 70.0);
    }
}

TEST_CASE("a car drives a lap as in the web version") {
    if (!isThere("test-pad-lap"))
        return;
    Trace trace(recording("test-pad-lap"));
    const lcd::Track track(lcd::loadTrack(kRepository / "test-content/tracks/test_pad/track_data.json"));
    lcd::TrackGround ground(track);
    Vehicle vehicle(bonneville(), ground, 0);
    follow(trace, vehicle, [&](Trace& t, Vehicle& v) {
        const auto now = [&](const std::string& name) { return t.row[t.at(name)]; };
        v.surroundings.airDensity = now("vehicle.airDensity");
        v.surroundings.air = now("vehicle.ambientC");
        v.surroundings.road = now("vehicle.trackTempC");
        v.setFuel(now("vehicle.fuelKg"));
        v.refit();
        // Twice, as the web version's car does: once when it is made, then on the grid
        const lcd::GridSlot& slot = track.data().grid.at(0);
        for (int i = 0; i < 2; i++)
            v.place({slot.position.x, slot.position.z}, slot.yaw);
        constexpr std::array<const char*, 4> names{"LF", "RF", "LR", "RR"};
        for (std::size_t i = 0; i < names.size(); i++)
            v.setColdPressure(i, now(std::string("wheel.") + names[i] + ".coldPressurePsi"));
        v.state().drive.gear = static_cast<int>(now("vehicle.gear"));
    });
}
