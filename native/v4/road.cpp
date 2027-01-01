#include "v4/road.hpp"

#include "core/exact_math.hpp"
#include "core/jsmath.hpp"

#include <cmath>
#include <cstdint>

namespace lcd::v4 {

namespace {

/// Of the original 64 stretches, for rates that stay the same a lap whatever the stretches
constexpr double kDensity = static_cast<double>(kRoadStretches) / 64.0;
constexpr std::size_t kMiddleLane = 2;
/// Rubber laid a second by a car on the line, before what its sliding adds
constexpr double kRubberRate = 9.0e-4;
/// Heavy rain rinses the line towards this rubber in about 20 minutes, the marbles three times as fast.
/// Estimates: no measured rate was found
constexpr double kWashedRubber = 0.35;
constexpr double kWashRate = 1.0 / 1200.0;
/// `rainOn` washes the road once this much rain has gathered (seconds of the heaviest): a step's share is
/// lost in the rounding of a 32-bit lane
constexpr double kRainLot = 0.1;
constexpr std::size_t kFluxFold = kRoadStretches / kFluxStretches;
constexpr std::size_t kBestWetSteps = 128;
constexpr std::size_t kBestRubberSteps = 200;

double clamp(double x, double low, double high) {
    return x < low ? low : x > high ? high : x;
}

double smoothstep(double a, double b, double x) {
    const double t = js::min(1.0, js::max(0.0, (x - a) / (b - a)));
    return t * t * (3.0 - 2.0 * t);
}

/// `bestGrip` at each step of wetness, dry to wet: the same curves as `sampleInto`'s at every step of rubber
const std::array<double, kBestWetSteps + 1>& bestGrips() {
    static const std::array<double, kBestWetSteps + 1> table = [] {
        std::array<double, kBestWetSteps + 1> out;
        out.fill(kRubberedGrip);
        for (std::size_t i = 1; i <= kBestWetSteps; i++) {
            const double wet = static_cast<double>(i) / static_cast<double>(kBestWetSteps);
            const double t = clamp((wet - kGrooveWetTransition) / (0.65 - kGrooveWetTransition), 0.0, 1.0);
            const double slippery = t * t * (3.0 - 2.0 * t);
            double best = 0.0;
            for (std::size_t j = 0; j <= kBestRubberSteps; j++) {
                const double r = static_cast<double>(j) / static_cast<double>(kBestRubberSteps);
                const double dr = r - kBaselineRubber;
                const double polish = clamp((r - 0.5) / 0.45, 0.0, 1.0);
                const double dry = 0.072 * dr - 0.015 * dr * (dr < 0.0 ? -dr : dr);
                const double g =
                    1.0 + dry * (1.0 - 0.75 * wet) - (0.055 * r + 0.03 * r * r) * slippery * polish;
                if (g > best)
                    best = g;
            }
            out[i] = best;
        }
        return out;
    }();
    return table;
}

/// The lane place (0 to 4) of a distance from the racing line, its two lanes and the second's weight
struct LaneAt {
    double u;
    std::size_t first;
    std::size_t second;
    double weight;
};

LaneAt laneAt(double aside) {
    const double raw = aside / kLaneSpacing + static_cast<double>(kMiddleLane);
    const double last = static_cast<double>(kRoadLanes - 1);
    const double u = raw < 0.0 ? 0.0 : raw > last ? last : raw;
    const double lowest = std::floor(u);
    const auto first = static_cast<std::size_t>(lowest);
    const std::size_t second = first < kRoadLanes - 1 ? first + 1 : first;
    return {u, first, second, u - lowest};
}

float narrow(double x) {
    return static_cast<float>(x);
}

} // namespace

double rubberOf(RubberStart start) {
    switch (start) {
    case RubberStart::Green:
        return 0.08;
    case RubberStart::Light:
        return 0.30;
    case RubberStart::Medium:
        return 0.50;
    case RubberStart::Natural:
        return kBaselineRubber;
    case RubberStart::Heavy:
        return 0.80;
    case RubberStart::Saturated:
        return 0.95;
    }
    return kBaselineRubber;
}

double wetnessOfWater(double mm) {
    if (!(mm > 0.0))
        return 0.0;
    return 1.0 - exact::exp(-mm / 0.4);
}

double wetGrooveGrip(double rubber, double wetness, double onLine, double severity) {
    if (!(wetness > kGrooveWetTransition) || !(rubber > 0.0) || !(onLine > 0.0) || !(severity > 0.0))
        return 0.0;
    const double r = js::min(1.0, js::max(0.0, rubber));
    const double w = js::min(1.0, js::max(0.0, wetness));
    const double transition = smoothstep(kGrooveWetTransition, 0.65, w);
    const double linear = -0.055 * r;
    const double squared = -0.03 * r * r;
    return (linear + squared) * transition * js::min(1.0, js::max(0.0, onLine)) * js::min(1.0, severity);
}

double bestGrip(double wetness) {
    if (!(wetness > 0.0))
        return kRubberedGrip;
    const double x = js::min(1.0, wetness) * static_cast<double>(kBestWetSteps);
    std::size_t i = static_cast<std::size_t>(std::floor(x));
    if (i > kBestWetSteps - 1)
        i = kBestWetSteps - 1;
    const auto& table = bestGrips();
    return table[i] + (table[i + 1] - table[i]) * (x - static_cast<double>(i));
}

Road::Road(double length, double baseTemperature_)
    : baseTemperature(baseTemperature_), length_(js::max(100.0, length)) {
    const double edge = exact::exp(-(5.0 * 5.0) / (2.0 * 2.1 * 2.1));
    const double near = exact::exp(-(2.5 * 2.5) / (2.0 * 2.1 * 2.1));
    grooveWeight_ = {edge, near, 1.0, near, edge};
    reset(kBaselineRubber);
}

void Road::reset(double rubber) {
    const double raw = fullGripHeld_ ? 1.0 : rubber;
    const double r = js::min(1.0, js::max(0.0, raw));
    lineRubber.fill(r);
    offLineMarbles.fill(0.0);
    warmth.fill(0.0);
    laneMarbles.fill(0.0f);
    rain_ = 0.0;
    for (std::size_t l = 0; l < kRoadLanes; l++) {
        // Above the baseline the rubber lies in the groove; below it the whole width starts even
        const double laneR =
            r >= kBaselineRubber ? kBaselineRubber + (r - kBaselineRubber) * grooveWeight_[l] : r;
        for (std::size_t s = 0; s < kRoadStretches; s++)
            laneRubber[s * kRoadLanes + l] = narrow(laneR);
    }
}

void Road::holdFullGrip(bool on) {
    fullGripHeld_ = on;
    if (on)
        reset(kBaselineRubber);
}

std::size_t Road::stretchOf(double s) const {
    const double u = std::fmod(std::fmod(s / length_, 1.0) + 1.0, 1.0);
    const double i =
        js::min(static_cast<double>(kRoadStretches - 1), std::floor(u * static_cast<double>(kRoadStretches)));
    return static_cast<std::size_t>(i);
}

void Road::deposit(double s, double aside, double line, double slide, double seconds, bool oneWheel) {
    // Something not finite (a car being put back) mustn't spoil a stretch for the rest of the session
    if (!std::isfinite(s + aside + line + slide + seconds) || seconds <= 0.0)
        return;
    if (pace <= 0.0 || fullGripHeld_)
        return;
    const double dt = seconds * pace;
    const std::size_t idx = stretchOf(s);
    const std::size_t base = idx * kRoadLanes;
    const LaneAt lane = laneAt(aside - line);
    const double energy = js::max(0.0, slide) * dt * kDensity;
    const double baseRate = (oneWheel ? kRubberRate * 0.25 : kRubberRate) * kDensity;
    const double sweepRate = (oneWheel ? 3.0e-5 : 1.2e-4) * kDensity;
    const double baseDelta = baseRate * dt + energy * 2.2e-9;
    const double sweepDelta = sweepRate * dt;
    // Rubber into the lanes driven over, and the marbles swept off them
    const double w0 = lane.first == lane.second ? 1.0 : 1.0 - lane.weight;
    const std::size_t cell0 = base + lane.first;
    const double r0 = laneRubber[cell0];
    const double nextR0 = r0 + baseDelta * w0 *
                                   (1.0 - kGrooveDustDamping * static_cast<double>(laneMarbles[cell0])) *
                                   (1.0 - r0);
    laneRubber[cell0] = nextR0 < 1.0 ? narrow(nextR0) : 1.0f;
    const double nextM0 = static_cast<double>(laneMarbles[cell0]) - sweepDelta * w0;
    laneMarbles[cell0] = nextM0 > 0.0 ? narrow(nextM0) : 0.0f;
    if (lane.second != lane.first && lane.weight > 0.0) {
        const std::size_t cell1 = base + lane.second;
        const double r1 = laneRubber[cell1];
        const double nextR1 = r1 + baseDelta * lane.weight *
                                       (1.0 - kGrooveDustDamping * static_cast<double>(laneMarbles[cell1])) *
                                       (1.0 - r1);
        laneRubber[cell1] = nextR1 < 1.0 ? narrow(nextR1) : 1.0f;
        const double nextM1 = static_cast<double>(laneMarbles[cell1]) - sweepDelta * lane.weight;
        laneMarbles[cell1] = nextM1 > 0.0 ? narrow(nextM1) : 0.0f;
    }
    // Hard sliding throws marbles out to the lanes off its path
    const double shedFrom = oneWheel ? 3'000.0 : 12'000.0;
    if (slide > shedFrom) {
        const double shed = (slide - shedFrom) * dt * 1.4e-8 * kDensity;
        for (std::size_t m = 0; m < kRoadLanes; m++) {
            const double lanesAway = std::abs(static_cast<double>(m) - lane.u);
            if (lanesAway >= 0.75) {
                const double share = lanesAway >= 1.5 ? 1.0 : 0.45;
                const std::size_t cell = base + m;
                laneMarbles[cell] =
                    narrow(js::min(1.0, static_cast<double>(laneMarbles[cell]) + shed * share));
            }
        }
    }
    mirror(idx);
    if (asphalt_)
        asphalt_->addFriction(idx, js::max(0.0, slide) * dt);
    // The asphalt warmed by the sliding
    const double coolDt = oneWheel ? dt * 0.25 : dt;
    const double t = warmth[idx];
    warmth[idx] = js::min(4.5, js::max(0.0, t + energy * 4.0e-9 - 0.008 * coolDt * t));
}

void Road::mirror(std::size_t stretch) {
    const std::size_t base = stretch * kRoadLanes;
    lineRubber[stretch] = laneRubber[base + kMiddleLane];
    offLineMarbles[stretch] = js::max(static_cast<double>(laneMarbles[base]),
                                      static_cast<double>(laneMarbles[base + kRoadLanes - 1]));
}

void Road::carPass(double s, double aside, double line, double slide, double seconds) {
    deposit(s, aside, line, slide, seconds, false);
}

void Road::wheelPass(double s, double aside, double line, double slide, double seconds) {
    deposit(s, aside, line, slide, seconds, true);
}

void Road::weatherWash(double rain, double seconds) {
    wash(rain, seconds, false);
}

void Road::rainOn(double rain, double seconds) {
    rain_ += clamp(rain, 0.0, 1.0) * seconds;
    if (rain_ >= kRainLot) {
        wash(1.0, rain_, true);
        rain_ = 0.0;
    }
}

void Road::wash(double rain, double seconds, bool onlyOff) {
    if (!(rain > 0.0) || !(seconds > 0.0) || !std::isfinite(rain + seconds))
        return;
    if (pace <= 0.0 || fullGripHeld_)
        return;
    const double k = 1.0 - exact::exp(-kWashRate * js::min(1.0, rain) * seconds * pace);
    const double keepMarbles = js::max(0.0, 1.0 - 3.0 * k);
    for (std::size_t i = 0; i < kRoadStretches; i++) {
        const std::size_t base = i * kRoadLanes;
        for (std::size_t cell = base; cell < base + kRoadLanes; cell++) {
            const double r = laneRubber[cell];
            if (!onlyOff || r > kWashedRubber)
                laneRubber[cell] = narrow(r + (kWashedRubber - r) * k);
            laneMarbles[cell] = narrow(static_cast<double>(laneMarbles[cell]) * keepMarbles);
        }
        mirror(i);
        warmth[i] *= keepMarbles;
    }
}

void Road::sampleInto(double s, double aside, double line, double wetness, double severity,
                      RoadSample& out) const {
    if (!std::isfinite(s) || !std::isfinite(aside) || !std::isfinite(line)) {
        out.grip = 1.0;
        out.marbles = 0.0;
        out.rubber = kBaselineRubber;
        out.temperature = baseTemperature;
        out.grooveWetPenalty = 0.0;
        return;
    }
    const auto n = static_cast<std::int64_t>(kRoadStretches);
    const double u = std::fmod(std::fmod(s / length_, 1.0) + 1.0, 1.0);
    const double fs = u * static_cast<double>(kRoadStretches) - 0.5;
    const double i0f = std::floor(fs);
    const auto i0 = static_cast<std::int64_t>(i0f);
    const auto s0 = static_cast<std::size_t>(((i0 % n) + n) % n);
    const std::size_t s1 = s0 + 1 < kRoadStretches ? s0 + 1 : 0;
    const double ts = fs - i0f;
    const double ws0 = 1.0 - ts;
    const LaneAt lane = laneAt(aside - line);
    const double wl0 = 1.0 - lane.weight;
    const std::size_t b0 = s0 * kRoadLanes;
    const std::size_t b1 = s1 * kRoadLanes;
    const auto lr = [&](std::size_t c) { return static_cast<double>(laneRubber[c]); };
    const auto lm = [&](std::size_t c) { return static_cast<double>(laneMarbles[c]); };
    const double r0 = lr(b0 + lane.first) * wl0 + lr(b0 + lane.second) * lane.weight;
    const double r1 = lr(b1 + lane.first) * wl0 + lr(b1 + lane.second) * lane.weight;
    const double rubber = r0 * ws0 + r1 * ts;
    const double m0 = lm(b0 + lane.first) * wl0 + lm(b0 + lane.second) * lane.weight;
    const double m1 = lm(b1 + lane.first) * wl0 + lm(b1 + lane.second) * lane.weight;
    const double marbles = m0 * ws0 + m1 * ts;
    // The groove's grip: 0 at the baseline, +2.3 % at 1, -4.3 % on a green road
    const double dr = rubber - kBaselineRubber;
    const double dryGroove = 0.072 * dr - 0.015 * dr * std::abs(dr);
    const double wet = std::isfinite(wetness) ? clamp(wetness, 0.0, 1.0) : 0.0;
    const double dryPart = dryGroove * (1.0 - 0.75 * wet);
    // Polished rubber seals the asphalt's pores, and is slicker than bare asphalt when wet
    const double polish = clamp((rubber - 0.5) / 0.45, 0.0, 1.0);
    const double penalty = wetGrooveGrip(rubber, wet, polish, severity);
    // Marbles: up to -7.5 %
    const double marblePenalty = marbles * 0.075;
    const double raw = 1.0 + dryPart + penalty - marblePenalty;
    const double temperature = asphalt_ ? asphalt_->cells[s0].skin * ws0 + asphalt_->cells[s1].skin * ts
                                        : baseTemperature + warmth[s0] * ws0 + warmth[s1] * ts;
    out.grip = clamp(raw, 0.82, 1.03);
    out.marbles = marbles;
    out.rubber = rubber;
    out.temperature = temperature;
    out.grooveWetPenalty = penalty;
}

RoadSample Road::sample(double s, double aside, double line, double wetness, double severity) const {
    RoadSample out;
    out.temperature = baseTemperature;
    sampleInto(s, aside, line, wetness, severity, out);
    return out;
}

void Road::sampleWheels(const std::array<double, 4>& s, const std::array<double, 4>& aside, double line,
                        const std::array<double, 4>& water, double wetness, double severity,
                        RoadSample& out) const {
    RoadSample one;
    for (std::size_t w = 0; w < 4; w++) {
        const double wet = water[w] > 0.0 ? wetnessOfWater(water[w]) : wetness;
        sampleInto(s[w], aside[w], line, wet, severity, one);
        out.wheelGrip[w] = one.grip;
        out.wheelMarbles[w] = one.marbles;
    }
}

double Road::meanLineRubber() const {
    double sum = 0.0;
    for (const double r : lineRubber)
        sum += r;
    return sum / static_cast<double>(kRoadStretches);
}

std::array<RoadFlux, kFluxStretches> Road::flux(float standingWater) const {
    const auto wetness = narrow(wetnessOfWater(static_cast<double>(standingWater)));
    std::array<RoadFlux, kFluxStretches> out;
    for (std::size_t g = 0; g < kFluxStretches; g++) {
        double rubber = 0.0, marbles = 0.0, temperature = 0.0;
        for (std::size_t s = g * kFluxFold; s < (g + 1) * kFluxFold; s++) {
            rubber += lineRubber[s];
            marbles += offLineMarbles[s];
            temperature += warmth[s];
        }
        const auto fold = static_cast<double>(kFluxFold);
        const double t = asphalt_ ? asphalt_->meanSkin(g * kFluxFold, (g + 1) * kFluxFold)
                                  : baseTemperature + temperature / fold;
        out[g] = {narrow(rubber / fold), wetness, wetness, narrow(marbles / fold), narrow(t),
                  standingWater,         0.0f};
    }
    return out;
}

void Road::enableAsphalt(const AsphaltMaterial& material) {
    asphalt_.emplace(material, baseTemperature);
}

void Road::stepAsphalt(double seconds, const AsphaltWeather& weather) {
    if (!asphalt_)
        enableAsphalt(AsphaltMaterial{});
    const double stretch = length_ / static_cast<double>(kRoadStretches);
    const double scaled = seconds * js::max(0.0, pace);
    if (scaled > 0.0)
        asphalt_->step(scaled, stretch, weather);
}

void wheelsOnTheLap(double carS, double carAside, double length, std::array<double, 2> car,
                    std::array<double, 2> tangent, std::array<double, 2> binormal,
                    const std::array<std::optional<std::array<double, 2>>, 4>& wheels, double wheelbase,
                    double halfTrack, std::array<double, 4>& s, std::array<double, 4>& aside) {
    const double l = length > 1.0 ? length : 1000.0;
    const double halfBase = (std::isfinite(wheelbase) && wheelbase > 0.5 ? wheelbase : 3.3) * 0.5;
    const double halfTrk = std::isfinite(halfTrack) && halfTrack > 0.3 ? halfTrack : 0.78;
    const auto [tx, tz] = tangent;
    const auto [bx, bz] = binormal;
    const auto [cx, cz] = car;
    for (std::size_t w = 0; w < 4; w++) {
        double ds = w < 2 ? halfBase : -halfBase;
        double dLat = w % 2 == 0 ? halfTrk : -halfTrk;
        if (const auto& at = wheels[w]; at && std::isfinite((*at)[0] + (*at)[1]) && std::isfinite(cx + cz)) {
            const double dx = (*at)[0] - cx;
            const double dz = (*at)[1] - cz;
            const double dSq = dx * dx + dz * dz;
            if (dSq > 0.1 && dSq < 25.0) {
                ds = dx * tx + dz * tz;
                dLat = dx * bx + dz * bz;
            }
        }
        const double raw = carS + ds;
        s[w] = std::fmod(std::fmod(raw, l) + l, l);
        aside[w] = carAside + dLat;
    }
}

} // namespace lcd::v4
