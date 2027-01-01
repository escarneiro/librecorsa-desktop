#include "net/steward/car_history.hpp"

#include "core/jsmath.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace lcd::net {

namespace {

/// So much of it is kept (ms)
constexpr double kKept = 12'000.0;
/// A way that got slower is found out (ms a second)
constexpr double kForgets = 2.0;
/// About so many packets make the average
constexpr int kAverageOf = 40;

double headingOf(const std::array<double, 4>& turn) {
    const auto [x, y, z, w] = turn;
    return js::atan2(2.0 * (x * z + w * y), 1.0 - 2.0 * (x * x + y * y));
}

} // namespace

const CarMoment* CarHistory::take(const CarPacket& packet, double arrival, std::string_view race) {
    const double took = arrival - packet.at;
    std::optional<double> best = quickest_;
    if (best)
        *best += (arrival - quickestAt_) / 1000.0 * kForgets;
    if (!best || took <= *best) {
        best = quickest_ = took;
        quickestAt_ = arrival;
    }
    count_++;
    late_ += (took - *best - late_) / std::min(count_, kAverageOf);

    const double at = packet.at + *best;
    if (!moments_.empty() && at <= moments_.back().at)
        return nullptr;
    const std::optional<RaceProgress>& progress = packet.info.race;
    moments_.push_back(
        {.at = at,
         .x = packet.position[0],
         .z = packet.position[2],
         .vx = packet.velocity[0],
         .vz = packet.velocity[2],
         .heading = headingOf(packet.turn),
         .turning = packet.spin[1],
         .speed = packet.speedKmh / 3.6,
         .brake = packet.brake,
         .throttle = packet.throttle,
         .along = packet.along,
         .distance = progress && progress->race == race ? std::optional(progress->distance) : std::nullopt,
         .inPits = packet.inPits,
         .offTrack = packet.offTrack,
         .hazard = packet.hazard});
    std::erase_if(moments_, [at](const CarMoment& it) { return it.at < at - kKept; });
    return &moments_.back();
}

std::span<const CarMoment> CarHistory::between(double from, double to) const {
    const auto first = std::ranges::lower_bound(moments_, from, {}, &CarMoment::at);
    const auto last = std::ranges::upper_bound(moments_, to, {}, &CarMoment::at);
    return first < last ? std::span(first, last) : std::span<const CarMoment>();
}

std::optional<CarMoment> CarHistory::at(double when, double farthest) const {
    if (moments_.empty())
        return std::nullopt;
    const auto after = std::ranges::lower_bound(moments_, when, {}, &CarMoment::at);
    if (after == moments_.begin())
        return after->at - when <= farthest ? std::optional(*after) : std::nullopt;
    const CarMoment& a = *(after - 1);
    if (after == moments_.end())
        return when - a.at <= farthest ? std::optional(a) : std::nullopt;
    const CarMoment& b = *after;
    if (when - a.at > farthest || b.at - when > farthest)
        return std::nullopt;
    const double share = (when - a.at) / js::max(1e-6, b.at - a.at);
    const auto mix = [share](double p, double q) { return p + (q - p) * share; };
    double turned = b.heading - a.heading;
    if (turned > std::numbers::pi)
        turned -= 2.0 * std::numbers::pi;
    if (turned < -std::numbers::pi)
        turned += 2.0 * std::numbers::pi;
    // Over the line it begins again
    constexpr double kLeap = 500.0;
    const CarMoment& near = share < 0.5 ? a : b;
    return CarMoment{.at = when,
                     .x = mix(a.x, b.x),
                     .z = mix(a.z, b.z),
                     .vx = mix(a.vx, b.vx),
                     .vz = mix(a.vz, b.vz),
                     .heading = a.heading + turned * share,
                     .turning = mix(a.turning, b.turning),
                     .speed = mix(a.speed, b.speed),
                     .brake = mix(a.brake, b.brake),
                     .throttle = mix(a.throttle, b.throttle),
                     .along = std::abs(b.along - a.along) < kLeap ? mix(a.along, b.along) : near.along,
                     .distance = a.distance && b.distance ? std::optional(mix(*a.distance, *b.distance))
                                 : b.distance             ? b.distance
                                                          : a.distance,
                     .inPits = near.inPits,
                     .offTrack = near.offTrack,
                     .hazard = near.hazard};
}

} // namespace lcd::net
