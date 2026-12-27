#include "render/wet_road.hpp"

#include "core/jsmath.hpp"
#include "sim/puddles.hpp"
#include "sim/wet_tyre.hpp"

#include <algorithm>
#include <utility>

namespace lcd {

namespace {

/// Farther away they aren't worth their cost (m)
constexpr double kLampReach = 140.0;
constexpr double kBeamReach = 120.0;
/// Of a beam's pool by day
constexpr double kByDay = 0.15;
/// The rings' clock never runs longer (s): single precision gets coarse
constexpr double kLongestRain = 4.0 * 3600.0;

std::size_t mostLamps(WaterDetail detail) {
    return detail == WaterDetail::Full ? kMostRoadLamps : detail == WaterDetail::Puddles ? 4 : 2;
}

/// How far a lamp turns to the eye: 0 from the side or behind, 1 nearly into it
double facing(const Vector3& at, const Vector3& aim, const Vector3& eye) {
    return smoothStep(dot(normalized(eye - at), aim), 0.2, 0.8);
}

} // namespace

WetRoad::WetRoad(const RoadWater& water)
    : wetness(lcd::wetness(water.beside)), lineWetness(lcd::wetness(water.onLine)),
      puddles(standingWater(water.beside)), linePuddles(standingWater(water.onLine)),
      rain(std::clamp(water.rain, 0.0, 1.0)) {}

void RingClock::advance(double seconds, double rain) {
    if (!(seconds > 0.0))
        return;
    if (rain > 0.001) {
        now_ += std::min(0.1, seconds);
        if (now_ > kLongestRain)
            now_ = 0.0;
    } else {
        now_ = 0.0;
    }
}

std::vector<RoadLamp> pickRoadLamps(std::span<const RoadLamp> lamps, const Vector3& eye, WaterDetail detail) {
    std::vector<std::pair<double, const RoadLamp*>> seen;
    for (const RoadLamp& lamp : lamps) {
        const double way = length(lamp.at - eye);
        double strength = std::ranges::max(lamp.light);
        if (lamp.aim)
            strength *= facing(lamp.at, *lamp.aim, eye);
        if (way <= kLampReach && strength > 0.0)
            seen.emplace_back(strength / std::max(4.0, way * way), &lamp);
    }
    std::ranges::stable_sort(seen, std::ranges::greater{}, &std::pair<double, const RoadLamp*>::first);
    seen.resize(std::min(seen.size(), mostLamps(detail)));
    std::vector<RoadLamp> out;
    for (const auto& [strength, lamp] : seen)
        out.push_back(*lamp);
    return out;
}

std::vector<RoadBeam> pickRoadBeams(std::span<const RoadBeam> beams, const Vector3& eye, WaterDetail detail,
                                    double night) {
    std::vector<RoadBeam> out;
    if (detail != WaterDetail::Full)
        return out;
    std::vector<std::pair<double, const RoadBeam*>> near;
    for (const RoadBeam& beam : beams)
        if (const double way = length(beam.at - eye); way <= kBeamReach)
            near.emplace_back(way, &beam);
    std::ranges::stable_sort(near, {}, &std::pair<double, const RoadBeam*>::first);
    const double seen = kByDay + (1.0 - kByDay) * night;
    for (const auto& [way, beam] : near) {
        const double strength = seen * beam->strength * (1.0 - facing(beam->at, beam->aim, eye));
        if (!(strength > 0.0) || out.size() == kMostRoadBeams)
            continue;
        out.push_back(*beam);
        out.back().strength = strength;
    }
    return out;
}

} // namespace lcd
