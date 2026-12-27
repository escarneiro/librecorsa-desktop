#include "content/car_signals.hpp"

#include "content/extfx_values.hpp"
#include "core/jsmath.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>

namespace lcd {

namespace {

using Json = nlohmann::json;
using Source = CarSignal::Source;

double between0And1(double v) {
    return v <= 0.0 ? 0.0 : v >= 1.0 ? 1.0 : v;
}

double share(double value, double low, double high) {
    if (!std::isfinite(value))
        return 0.0;
    if (high <= low)
        return value >= low ? 1.0 : 0.0;
    return between0And1((value - low) / (high - low));
}

/// What a source reads if the mod doesn't say from where to where. Without an end of its own it goes to `high`, or,
/// where only a beginning is given, is all there from that on.
struct Range {
    double low;
    double high;
    bool endsAtLow;
};

std::pair<Source, Range> sourceOf(const std::string& name) {
    static const std::pair<const char*, std::pair<Source, Range>> kSources[] = {
        {"always", {Source::Always, {}}},
        {"headlights", {Source::Headlights, {}}},
        {"low_beam", {Source::Headlights, {}}},
        {"parking", {Source::Headlights, {}}},
        {"license_plate", {Source::Headlights, {}}},
        {"dash", {Source::Headlights, {}}},
        {"interior", {Source::Headlights, {}}},
        {"high_beam", {Source::HighBeam, {}}},
        {"fog_front", {Source::Fog, {}}},
        {"fog_rear", {Source::Fog, {}}},
        {"rain_light", {Source::RainLight, {}}},
        {"brake", {Source::Brake, {}}},
        {"reverse", {Source::Reverse, {}}},
        {"turn_left", {Source::TurnLeft, {}}},
        {"turn_right", {Source::TurnRight, {}}},
        {"hazard", {Source::Hazard, {}}},
        {"open_door", {Source::Switch, {}}},
        {"pit_limiter", {Source::PitLimiter, {}}},
        {"abs", {Source::Abs, {}}},
        {"tc", {Source::TractionControl, {}}},
        {"rpm", {Source::Rpm, {4000.0, 8000.0, true}}},
        {"speed", {Source::Speed, {80.0, 200.0, true}}},
        {"throttle", {Source::Throttle, {0.05, 1.0, false}}},
        {"steer", {Source::Steering, {0.1, 1.0, false}}},
        {"turbo", {Source::Turbo, {0.1, 2.0, false}}},
        {"fuel_low", {Source::FuelLow, {5.0, 0.0, false}}},
        {"water_temp", {Source::WaterTemperature, {90.0, 110.0, false}}},
        {"oil_temp", {Source::OilTemperature, {100.0, 125.0, false}}},
        {"engine_stalled", {Source::Stalled, {}}},
    };
    const auto found = std::ranges::find(kSources, name, [](const auto& s) { return std::string_view(s.first); });
    return found == std::end(kSources) ? std::pair(Source::None, Range{}) : found->second;
}

} // namespace

CarReadings readingsOf(const DriveState& car) {
    CarReadings out{.throttle = car.throttle,
                    .brake = car.brake,
                    .steering = car.pose.steering,
                    .gear = car.gear,
                    .rpm = car.engineRpm,
                    .speedKmh = std::max(0.0, car.place.forwards * 3.6),
                    .boostBar = car.boostBar,
                    .fuel = car.fuel,
                    .stalled = car.stalled,
                    .mostSlip = car.slips.front().combined};
    for (const WheelSlip& wheel : car.slips)
        out.mostSlip = std::max(out.mostSlip, wheel.combined);
    for (std::size_t i = 0; i < kWheels; i++)
        out.brakeTemps[i] = car.tyres[i].brake;
    if (car.damage) {
        out.brokenFront = car.damage->front;
        out.brokenRear = car.damage->rear;
        out.broken = car.damage->overall;
    }
    return out;
}

CarSignal CarSignal::in(const Json& entry) {
    CarSignal out;
    const std::string name = textIn(entry, "source");
    const auto [source, usual] = sourceOf(name);
    out.source = source;
    if (name.size() == 7 && name.starts_with("extra_") && name[6] >= 'a' && name[6] <= 'h') {
        out.source = Source::Switch;
        out.which = static_cast<std::size_t>(name[6] - 'a');
    }
    const std::optional<double> low = numberIn(entry, "inputThreshold");
    const std::optional<double> high = numberIn(entry, "inputMax");
    out.low = low.value_or(usual.low);
    out.high = high.value_or(low && usual.endsAtLow ? *low : usual.high);
    out.inverted = jsTruthy(entry, "invert");
    out.onlyWithHeadlights = jsTruthy(entry, "requireHeadlights");
    return out;
}

double CarSignal::level(const CarReadings& car, const CarSurroundings& around) const {
    if (onlyWithHeadlights && !around.headlights)
        return 0.0;
    constexpr double kPressed = 0.4;
    constexpr double kSlips = 0.22;
    const auto when = [](bool on) { return on ? 1.0 : 0.0; };
    const double raw = [&] {
        switch (source) {
        case Source::None:
            return 0.0;
        case Source::Always:
            return 1.0;
        case Source::Headlights:
            return when(around.headlights);
        case Source::HighBeam:
            return when(around.headlights && around.highBeam);
        case Source::Fog:
            return when(around.headlights && around.rain > 0.25);
        case Source::RainLight:
            return when(around.rain > 0.2 || around.pitLimiter);
        case Source::Brake:
            return when(car.brake > 0.05);
        case Source::Reverse:
            return when(car.gear < 0);
        case Source::TurnLeft:
            return when(around.turnLeft || around.hazard);
        case Source::TurnRight:
            return when(around.turnRight || around.hazard);
        case Source::Hazard:
            return when(around.hazard);
        case Source::Switch:
            return when(around.switches[which]);
        case Source::PitLimiter:
            return when(around.pitLimiter);
        case Source::Abs:
            return when(car.brake > kPressed && car.mostSlip > kSlips);
        case Source::TractionControl:
            return when(car.throttle > kPressed && car.mostSlip > kSlips);
        case Source::Rpm:
            return share(car.rpm, low, high);
        case Source::Speed:
            return share(car.speedKmh, low, high);
        case Source::Throttle:
            return share(car.throttle, low, high);
        case Source::Steering:
            return share(std::abs(car.steering), low, high);
        case Source::Turbo:
            return share(car.boostBar, low, high);
        case Source::FuelLow:
            return when(car.fuel <= low);
        case Source::WaterTemperature:
            return share(waterTemperature(car), low, high);
        case Source::OilTemperature:
            return share(oilTemperature(car), low, high);
        case Source::Stalled:
            return when(car.stalled);
        }
        return 0.0;
    }();
    return inverted ? 1.0 - raw : raw;
}

double waterTemperature(const CarReadings& car) {
    return 82.0 + between0And1(car.rpm / 12000.0) * 18.0 + between0And1(car.throttle) * 6.0;
}

double oilTemperature(const CarReadings& car) {
    return 90.0 + between0And1(car.rpm / 12000.0) * 24.0 + between0And1(car.throttle) * 8.0;
}

double lagged(double now, double to, double seconds, double upS, double downS) {
    const double constant = to >= now ? upS : downS;
    if (!(constant > 1e-4) || !(seconds > 0.0))
        return to;
    return now + (to - now) * (1.0 - js::exp(-seconds / constant));
}

bool blinksOn(double seconds, double hz, double duty, double offsetS) {
    if (!(hz > 0.0))
        return true;
    const double phase = std::fmod(std::fmod((seconds + offsetS) * hz, 1.0) + 1.0, 1.0);
    return phase < duty;
}

} // namespace lcd
