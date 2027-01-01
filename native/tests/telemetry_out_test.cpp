/// The telemetry packet against what the web's own code wrote (tools/telemetry-out-reference.ts): to the
/// character for made-up telemetry, to the last bit for the rest. The packets of whole drives are checked in
/// driven_car_test.
#include "content/car_file.hpp"
#include "input/telemetry_out.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <bit>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <limits>
#include <numbers>
#include <string>

namespace {

using Json = nlohmann::json;

const Json& reference() {
    static const Json made = [] {
        std::ifstream in(std::filesystem::path(LCD_REPOSITORY) / "native/tests/telemetry_out_reference.json");
        REQUIRE(in.is_open());
        return Json::parse(in);
    }();
    return made;
}

constexpr double kNothing = std::numeric_limits<double>::quiet_NaN();

/// JSON's null is what the web's car didn't say, "NaN" a NaN it gave; the packet treats both alike
double number(const Json& of, const char* key) {
    const Json* v = of.contains(key) ? &of[key] : nullptr;
    return v && v->is_number() ? v->get<double>() : kNothing;
}
double numberIn(const Json& v) {
    return v.is_number() ? v.get<double>() : kNothing;
}
bool flag(const Json& of, const char* key) {
    return of.contains(key) && of[key].is_boolean() && of[key].get<bool>();
}
std::array<double, 4> four(const Json& of, const char* key) {
    std::array<double, 4> out{};
    for (std::size_t i = 0; i < 4; i++)
        out[i] = numberIn(of[key][i]);
    return out;
}

lcd::TelemetryIn telemetryOf(const Json& t) {
    lcd::TelemetryIn in;
    in.speedKmh = number(t, "speedKmh");
    in.rpm = number(t, "rpm");
    in.gear = number(t, "gear");
    in.throttle = number(t, "throttle");
    in.brake = number(t, "brake");
    in.steering = number(t, "steering");
    in.clutch = number(t, "clutch");
    in.lateralG = number(t, "lateralG");
    in.longitudinalG = number(t, "longitudinalG");
    in.chassisVerticalG = number(t, "chassisVerticalG");
    in.ersBatteryPercent = number(t, "ersBatteryPercent");
    in.boosts = flag(t, "manualOverrideActive");
    if (t["f12026"].is_object()) {
        in.drsOpen = flag(t["f12026"], "CHANGED_DRS_OPEN");
        in.absActive = flag(t["f12026"], "absActive");
        in.tcActive = flag(t["f12026"], "tcActive");
    }
    in.aeroMode = t["activeAeroMode"].is_string() ? t["activeAeroMode"].get<std::string>() : "";
    in.fuelKg = number(t, "fuelKg");
    in.tyreTempC = four(t, "tireTempsC");
    in.tyrePsi = four(t, "tirePressuresPsi");
    in.tyreWearPct = four(t, "tireWearPct");
    in.brakeTempC = four(t, "brakeTempsC");
    in.slipRatios = four(t, "wheelSlipRatios");
    in.travelMm = four(t, "suspensionTravelMm");
    for (std::size_t i = 0; i < 4; i++) {
        const Json& kind = t["wheelSurfaces"][i];
        in.surfaces[i] = kind.is_string() ? kind.get<std::string>() : "";
        // As `axleSlipFromTelemetry` reads them: a missing value is 0 there (`?? 0`), NaN stays NaN
        const auto read = [&](const char* key) {
            const Json& v = t[key][i];
            return v.is_null() ? 0.0 : numberIn(v);
        };
        in.slips[i] = {.load = read("wheelLoadsN"),
                       .angle = read("wheelSlipAnglesDeg") / (180.0 / std::numbers::pi),
                       .combined = read("tireSlipRatio"),
                       .ratio = read("wheelSlipRatios"),
                       .onRoad = true};
    }
    in.lap = number(t, "lapCount");
    in.lapTimeMs = number(t, "currentLapTimeMs");
    in.lastLapMs = number(t, "lastLapTimeMs");
    in.bestLapMs = number(t, "bestLapTimeMs");
    in.position = t["race"].is_object() ? number(t["race"], "position") : kNothing;
    in.trackProgress = number(t, "trackProgress");
    in.onKerb = flag(t, "onKerbLeft") || flag(t, "onKerbRight");
    in.offTrack = flag(t, "offTrack");
    in.steeringTorque = number(t, "ffbTorqueNorm");
    return in;
}

bool same(double a, const Json& b) {
    return std::bit_cast<std::uint64_t>(a) == std::bit_cast<std::uint64_t>(b.get<double>());
}

} // namespace

TEST_CASE("telemetry out: packets are written as the web writes them") {
    int checked = 0;
    for (const Json& entry : reference().at("packets")) {
        const Json& e = entry["extra"];
        const lcd::TelemetryExtra extra{.car = e["car"],
                                        .track = e["track"],
                                        .maxRpm = e["maxRpm"],
                                        .limiterRpm = e.value("limiterRpm", 0.0),
                                        .shiftRpm = e.value("shiftRpm", 0.0),
                                        .gearCount = e.value("gearCount", 0.0),
                                        .yawRate = number(e, "yawRateRadS"),
                                        .pitch = number(e, "pitchRad"),
                                        .roll = number(e, "rollRad"),
                                        .nowMs = e["nowMs"]};
        // A NaN given as the rounding's own input (yaw, pitch, roll) reads as 0 there, as null does here
        const lcd::TelemetryPacket live = lcd::telemetryPacket(telemetryOf(entry["telemetry"]), extra);
        CAPTURE(checked);
        REQUIRE(lcd::telemetryJson(live) == entry["live"].get<std::string>());
        CHECK(lcd::telemetryJson(lcd::restingPacket(live, extra.nowMs + 16.7)) ==
              entry["neutral"].get<std::string>());
        checked++;
    }
    CHECK(checked == 400);
}

TEST_CASE("telemetry out: no more than 60 a second, and one resting packet when driving stops") {
    lcd::TelemetryScheduler scheduler(60.0);
    int lives = 0;
    int resting = 0;
    for (const Json& frame : reference().at("frames")) {
        const auto action =
            scheduler.step(frame[0], frame[1].get<double>() != 0.0, frame[2].get<double>() != 0.0);
        const int expected = frame[3];
        REQUIRE(static_cast<int>(action) == expected);
        lives += expected == 0;
        resting += expected == 1;
    }
    CHECK(lives > 3000);
    CHECK(resting > 5);
}

TEST_CASE("telemetry out: pitch, roll and the balance at the limit") {
    for (const Json& a : reference().at("angles")) {
        const lcd::ChassisAngles out = lcd::chassisAngles({.x = a[0], .y = a[1], .z = a[2], .w = a[3]});
        CHECK(same(out.pitch, a[4]));
        CHECK(same(out.roll, a[5]));
    }
    for (const Json& c : reference().at("cues")) {
        std::array<lcd::WheelSlip, 4> slips{};
        for (std::size_t i = 0; i < 4; i++)
            slips[i] = {.load = c["wheelLoadsN"][i],
                        .angle = c["wheelSlipAnglesDeg"][i].get<double>() / (180.0 / std::numbers::pi),
                        .combined = c["tireSlipRatio"][i],
                        .ratio = c["wheelSlipRatios"][i],
                        .onRoad = true};
        const lcd::HandlingCues out = lcd::handlingCues(slips);
        CHECK(same(out.understeer, c["understeer"]));
        CHECK(same(out.oversteer, c["oversteer"]));
    }
}

TEST_CASE("telemetry out: what a dashboard is told of each car") {
    for (const auto& [model, figures] : reference().at("models").items()) {
        if (model == "f12026-car")
            continue;
        CAPTURE(model);
        const lcd::TelemetryCar car = lcd::telemetryCar(lcd::ownCar(model));
        CHECK(car.maxRpm == figures["maxRpm"].get<double>());
        CHECK(car.limiterRpm == figures["limiterRpm"].get<double>());
        CHECK(car.shiftRpm == figures["shiftRpm"].get<double>());
        CHECK(car.gearCount == figures["gearCount"].get<double>());
    }
    // A car of no model the web knows tells of no dial, but still of its own limiter and gears
    lcd::CarData odd = lcd::ownCar("vw-scirocco-gtx");
    odd.model = "somebody's";
    CHECK(lcd::telemetryCar(odd).maxRpm == 0.0);
    CHECK(lcd::telemetryCar(odd).gearCount == 5.0);
}
