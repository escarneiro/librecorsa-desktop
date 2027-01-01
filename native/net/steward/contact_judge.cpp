#include "net/steward/contact_judge.hpp"

#include "core/jsmath.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>

namespace lcd::net {

namespace {

constexpr double kLength = 5.0;
constexpr double kWidth = 1.95;
/// A moment is looked for so near (ms)
constexpr double kNear = 200.0;
/// Before the push of the touch has changed anything (ms)
constexpr double kBefore = 150.0;

struct Direction {
    double x = 0.0;
    double z = 0.0;
};

/// Where the two were going before it
std::optional<Direction> roadDirection(const CarHistory& one, const CarHistory& other, double at) {
    constexpr double kFrom = 1200.0;
    constexpr double kTo = 300.0;
    Direction sum;
    for (const CarHistory* const car : {&one, &other})
        for (const CarMoment& it : car->between(at - kFrom, at - kTo)) {
            sum.x += it.vx;
            sum.z += it.vz;
        }
    const auto unit = [](const Direction& of) -> std::optional<Direction> {
        const double length = js::hypot(of.x, of.z);
        return length > 1e-3 ? std::optional(Direction{of.x / length, of.z / length}) : std::nullopt;
    };
    if (const auto moving = unit(sum))
        return moving;
    const auto a = one.at(at, kNear);
    const auto b = other.at(at, kNear);
    if (!a || !b)
        return std::nullopt;
    return unit({js::sin(a->heading) + js::sin(b->heading), js::cos(a->heading) + js::cos(b->heading)});
}

bool spins(const CarMoment& it) {
    constexpr double kTurns = 1.6;
    constexpr double kSlides = 50.0 * std::numbers::pi / 180.0;
    constexpr double kSlow = 4.0;
    if (std::abs(it.turning) > kTurns)
        return true;
    if (it.speed <= kSlow)
        return false;
    double slide = js::atan2(it.vx, it.vz) - it.heading;
    while (slide > std::numbers::pi)
        slide -= 2.0 * std::numbers::pi;
    while (slide < -std::numbers::pi)
        slide += 2.0 * std::numbers::pi;
    return std::abs(slide) > kSlides;
}

} // namespace

ContactVerdict judgeTouch(const CarHistory& one, const CarHistory& other, double at, double reported) {
    constexpr double kFarthest = 7.5;
    /// On average (ms)
    constexpr double kTooLate = 60.0;
    /// A report may say so much more than both cars' own words (m/s)
    constexpr double kSlack = 2.0;
    constexpr double kBrakes = 0.3;
    constexpr double kPunt = 4.0;

    ContactVerdict out{.closing = reported};
    const auto then = one.at(at, kNear);
    const auto thenOther = other.at(at, kNear);
    const auto road = roadDirection(one, other, at);
    if (!then || !thenOther || !road || js::hypot(thenOther->x - then->x, thenOther->z - then->z) > kFarthest)
        return out;

    const CarMoment first = one.at(at - kBefore, kNear).value_or(*then);
    const CarMoment second = other.at(at - kBefore, kNear).value_or(*thenOther);
    const auto along = [&road](const CarMoment& p, const CarMoment& q) {
        return (q.x - p.x) * road->x + (q.z - p.z) * road->z;
    };
    const auto across = [&road](double x, double z) { return x * road->z + z * -road->x; };
    out.turned = along(first, second) < 0.0;
    const CarMoment& behind = out.turned ? second : first;
    const CarMoment& before = out.turned ? first : second;
    const double ahead = along(behind, before);
    const double beside = across(before.x - behind.x, before.z - behind.z);
    const double gap = js::hypot(before.x - behind.x, before.z - behind.z);
    const double closing = gap > 1e-3 ? ((behind.vx - before.vx) * (before.x - behind.x) +
                                         (behind.vz - before.vz) * (before.z - behind.z)) /
                                            gap
                                      : 0.0;
    out.closing = js::max(closing, js::min(reported, js::max(0.0, closing) + kSlack));
    out.confirmed = true;
    // No two cars are in each other
    out.doubtful = one.lateness() > kTooLate || other.lateness() > kTooLate ||
                   (std::abs(ahead) < 0.3 * kLength && std::abs(beside) < 0.5 * kWidth);
    if (out.doubtful)
        return out;
    const ContactBlame blame =
        blameFor({.speed = out.closing,
                  .ahead = ahead,
                  .lateral = {0.0, beside},
                  .across = {across(behind.vx, behind.vz), across(before.vx, before.vz)}});
    out.guilty = blame.side;
    out.why = blame.why;
    out.punt = blame.why == RaceFault::HitAhead && before.brake >= kBrakes && out.closing >= kPunt;
    return out;
}

Aftermath aftermathOf(const CarHistory& car, double at, double window) {
    constexpr double kAround = 300.0;
    constexpr double kBlindFor = 100.0;
    /// A spin in so long before it was the car's own (ms)
    constexpr double kOwnSpin = 1000.0;
    constexpr double kLost = 8.0;
    constexpr double kLostShare = 0.4;
    std::optional<CarMoment> before = car.at(at - kBefore, kAround);
    if (!before)
        before = car.at(at, kAround);
    const bool spun =
        (before && spins(*before)) || std::ranges::any_of(car.between(at - kOwnSpin, at - kBefore), spins);
    const std::span<const CarMoment> after = car.between(at + kBlindFor, at + window);
    Aftermath out;
    double slowest = std::numeric_limits<double>::infinity();
    for (const CarMoment& it : after) {
        out.spun = out.spun || (!spun && spins(it));
        out.off = out.off || (it.offTrack && !(before && before->offTrack));
        slowest = js::min(slowest, it.speed);
    }
    const double speed = before ? before->speed : 0.0;
    out.slowed = !spun && !after.empty() && speed - slowest > js::max(kLost, kLostShare * speed);
    return out;
}

} // namespace lcd::net
