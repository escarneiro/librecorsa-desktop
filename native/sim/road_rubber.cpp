#include "sim/road_rubber.hpp"

#include "core/jsmath.hpp"

#include <algorithm>
#include <cmath>

namespace lcd {
namespace {

constexpr double kLaneWidth = 2.5;
constexpr std::size_t kMiddle = 2;
/// The rates below are for a lap in 64 parts
constexpr double kFiner = 4.0;

// Of one wheel, each second: the rubber that rolling lays, and the loose bits it sweeps away
constexpr double kLaid = 9.0e-4 * 0.25;
constexpr double kSwept = 3.0e-5;
// For each joule of sliding
constexpr double kLaidBySliding = 2.2e-9;
constexpr double kThrown = 1.4e-8;
constexpr double kWarmed = 4.0e-9;
/// A slide throws loose bits past this power (W)
constexpr double kThrows = 3000.0;
/// Loose bits keep rubber off the road
constexpr double kDust = 0.25;
/// °C, and its share lost each second
constexpr double kWarmest = 4.5;
constexpr double kCools = 0.008;

// Heavy rain washes the road to this level, in so many seconds
constexpr double kWashed = 0.35;
constexpr double kWashRate = 1.0 / 1200.0;

/// Where across the lanes: the lower one, and the share of the one above it
struct Across {
    double at;
    std::size_t low;
    std::size_t high;
    double share;
};
Across across(double aside, std::size_t lanes) {
    const auto last = static_cast<double>(lanes - 1);
    const double raw = aside / kLaneWidth + static_cast<double>(kMiddle);
    const double at = raw < 0.0 ? 0.0 : raw > last ? last : raw;
    const auto low = static_cast<std::size_t>(std::floor(at));
    return {at, low, std::min(low + 1, lanes - 1), at - static_cast<double>(low)};
}

double smooth(double from, double to, double x) {
    const double t = js::min(1.0, js::max(0.0, (x - from) / (to - from)));
    return t * t * (3.0 - 2.0 * t);
}

/// Added to the grip: polished rubber is slicker than bare asphalt once it is wet
double slickerWet(double rubber, double wetness, double polish, double severity) {
    constexpr double kFrom = 0.18;
    if (!(wetness > kFrom) || !(rubber > 0.0) || !(polish > 0.0) || !(severity > 0.0))
        return 0.0;
    const double r = js::min(1.0, js::max(0.0, rubber));
    return (-0.055 * r + -0.03 * r * r) * smooth(kFrom, 0.65, js::min(1.0, js::max(0.0, wetness))) *
           js::min(1.0, js::max(0.0, polish)) * js::min(1.0, severity);
}

} // namespace

std::optional<double> rubberOf(std::string_view id) {
    for (const RubberStart& start : kRubberStarts)
        if (start.id == id)
            return start.level;
    return std::nullopt;
}

RoadRubber::RoadRubber(double length, double level, double pace)
    : length_(js::max(100.0, length)), pace_(pace) {
    constexpr double kWidth = 2.1;
    const double start = js::min(1.0, js::max(0.0, level));
    Lanes lanes{};
    for (std::size_t lane = 0; lane < kLanes; lane++) {
        const double away = std::abs(static_cast<double>(lane) - static_cast<double>(kMiddle)) * kLaneWidth;
        const double share = lane == kMiddle ? 1.0 : js::exp(-(away * away) / (2.0 * kWidth * kWidth));
        // More than usual lies on the line, less is the same all over
        lanes[lane] = static_cast<float>(
            start >= kUsualRubber ? kUsualRubber + (start - kUsualRubber) * share : start);
    }
    rubber_.fill(lanes);
    onLine_.fill(start);
}

void RoadRubber::lay(double s, double aside, double sliding, double seconds) {
    if (!std::isfinite(s + aside + sliding + seconds) || seconds <= 0.0 || pace_ <= 0.0)
        return;
    const double time = seconds * pace_;
    const double lap = std::fmod(std::fmod(s / length_, 1.0) + 1.0, 1.0);
    const std::size_t part =
        std::min(kParts - 1, static_cast<std::size_t>(std::floor(lap * static_cast<double>(kParts))));
    Lanes& rubber = rubber_[part];
    Lanes& marbles = marbles_[part];
    const Across on = across(aside, kLanes);
    const double energy = js::max(0.0, sliding) * time * kFiner;
    const double laid = kLaid * kFiner * time + energy * kLaidBySliding;
    const double swept = kSwept * kFiner * time;

    const auto roll = [&](std::size_t lane, double share) {
        const double before = static_cast<double>(rubber[lane]);
        const double after =
            before + laid * share * (1.0 - kDust * static_cast<double>(marbles[lane])) * (1.0 - before);
        rubber[lane] = static_cast<float>(after < 1.0 ? after : 1.0);
        const double left = static_cast<double>(marbles[lane]) - swept * share;
        marbles[lane] = static_cast<float>(left > 0.0 ? left : 0.0);
    };
    roll(on.low, on.low == on.high ? 1.0 : 1.0 - on.share);
    if (on.high != on.low && on.share > 0.0)
        roll(on.high, on.share);

    if (sliding > kThrows) {
        const double thrown = (sliding - kThrows) * time * kThrown * kFiner;
        for (std::size_t lane = 0; lane < kLanes; lane++) {
            const double away = std::abs(static_cast<double>(lane) - on.at);
            if (away >= 0.75)
                marbles[lane] = static_cast<float>(
                    js::min(1.0, static_cast<double>(marbles[lane]) + thrown * (away >= 1.5 ? 1.0 : 0.45)));
        }
    }

    onLine_[part] = static_cast<double>(rubber[kMiddle]);
    double& warmer = warmer_[part];
    warmer = js::min(kWarmest, js::max(0.0, warmer + energy * kWarmed - kCools * (time * 0.25) * warmer));
}

void RoadRubber::wash(double rain, double seconds) {
    if (!(rain > 0.0) || !(seconds > 0.0) || !std::isfinite(rain + seconds) || pace_ <= 0.0)
        return;
    const double gone = 1.0 - js::exp(-kWashRate * js::min(1.0, rain) * seconds * pace_);
    const double kept = js::max(0.0, 1.0 - 3.0 * gone);
    for (std::size_t part = 0; part < kParts; part++) {
        for (float& level : rubber_[part])
            level = static_cast<float>(static_cast<double>(level) +
                                       (kWashed - static_cast<double>(level)) * gone);
        for (float& level : marbles_[part])
            level = static_cast<float>(static_cast<double>(level) * kept);
        onLine_[part] = static_cast<double>(rubber_[part][kMiddle]);
        warmer_[part] *= kept;
    }
}

RoadRubber::Here RoadRubber::at(double s, double aside, double wetness, double severity) const {
    if (!std::isfinite(s) || !std::isfinite(aside))
        return {};
    constexpr auto kAll = static_cast<double>(kParts);
    const double place = std::fmod(std::fmod(s / length_, 1.0) + 1.0, 1.0) * kAll - 0.5;
    const double before = std::floor(place);
    const std::size_t p0 = before < 0.0 ? kParts - 1 : static_cast<std::size_t>(before) % kParts;
    const std::size_t p1 = (p0 + 1) % kParts;
    const double t = place - before;
    const Across on = across(aside, kLanes);
    const auto between = [&](const std::array<Lanes, kParts>& levels) {
        const auto of = [&](std::size_t part) {
            return static_cast<double>(levels[part][on.low]) * (1.0 - on.share) +
                   static_cast<double>(levels[part][on.high]) * on.share;
        };
        return of(p0) * (1.0 - t) + of(p1) * t;
    };

    Here out;
    out.rubber = between(rubber_);
    out.marbles = between(marbles_);
    const double more = out.rubber - kUsualRubber;
    const double wet = std::isfinite(wetness) ? clamp(wetness, 0.0, 1.0) : 0.0;
    const double dry = (0.072 * more - 0.015 * more * std::abs(more)) * (1.0 - 0.75 * wet);
    const double polish = clamp((out.rubber - 0.5) / 0.45, 0.0, 1.0);
    const double grip =
        1.0 + dry + slickerWet(out.rubber, wet, polish, severity) - out.marbles * 0.075;
    out.grip = clamp(grip, 0.82, 1.03);
    out.warmer = {warmer_[p0] * (1.0 - t), warmer_[p1] * t};
    return out;
}

double RoadRubber::onLine() const {
    double sum = 0.0;
    for (const double level : onLine_)
        sum += level;
    return sum / static_cast<double>(kParts);
}

} // namespace lcd
