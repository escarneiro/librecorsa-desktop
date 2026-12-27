#include "sim/car_damage.hpp"

#include "core/jsmath.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>
#include <vector>

namespace lcd {

namespace {

struct Level {
    double scale;
    /// A hit this fast puts the car out (m/s)
    double out;
};
Level levelOf(DamageLevel level) {
    switch (level) {
    case DamageLevel::Reduced:
        return {0.5, 34.0};
    case DamageLevel::Full:
        return {1.0, 24.0};
    case DamageLevel::Off:
        break;
    }
    return {0.0, std::numeric_limits<double>::infinity()};
}

/// From which speed on each part breaks (m/s)
struct Against {
    /// Of the hit's speed
    double severity;
    double bodyFrom;
    double bodyFull;
    double bodyPower;
    double suspensionFrom;
    double punctureFrom;
};
constexpr Against kWall{1.25, 2.0, 20.0, 1.3, 6.0, 4.0};
/// Bumpers and bodywork give, and share what they carry: a light touch breaks nothing
constexpr Against kCar{1.0, 4.0, 24.0, 1.85, 8.0, 6.5};
constexpr double kSuspensionFull = 22.0;
/// How far a wheel turns that is bent all the way (rad)
constexpr double kBentToe = 0.04;
/// Less than this is a scratch
constexpr double kScratch = 0.02;
constexpr double kLeastShown = 0.03;

constexpr double kAlertQuietMs = 2500.0;

DamageZone zoneAt(double x, double z, double halfLength, double halfWidth) {
    const double ahead = z / halfLength;
    const double across = x / halfWidth;
    if (std::abs(ahead) * 1.4 >= std::abs(across))
        return ahead >= 0.0 ? DamageZone::Front : DamageZone::Rear;
    return across >= 0.0 ? DamageZone::Left : DamageZone::Right;
}

/// The wheel that a hit lands on, if any
std::optional<std::size_t> wheelAt(double x, double z, double halfLength, double halfWidth) {
    if (std::abs(z) < 0.45 * halfLength || std::abs(x) < 0.45 * halfWidth)
        return std::nullopt;
    return (z > 0.0 ? 0U : 2U) + (x > 0.0 ? 0U : 1U);
}

/// It got worse, past a level that changes how the car drives or by a lot at once
bool worsened(double before, double now, double moderate = 0.25, double severe = 0.55, double jump = 0.2) {
    if (now <= before + 1e-4)
        return false;
    return (before < moderate && now >= moderate) || (before < severe && now >= severe) ||
           now - before >= jump;
}

int urgencyOf(DamageAlert::Kind kind) {
    switch (kind) {
    case DamageAlert::Kind::Out:
        return 5;
    case DamageAlert::Kind::Puncture:
        return 4;
    case DamageAlert::Kind::Steering:
        return 3;
    case DamageAlert::Kind::Suspension:
        return 2;
    case DamageAlert::Kind::Front:
    case DamageAlert::Kind::Rear:
    case DamageAlert::Kind::Side:
        break;
    }
    return 1;
}

std::optional<DamageAlert> found(const DamageReading& before, const DamageReading& now) {
    using Kind = DamageAlert::Kind;
    DamageAlert out;
    out.overall = js::round(now.overall * 100.0);
    if (now.out && !before.out) {
        out.kind = Kind::Out;
        out.critical = true;
        return out;
    }
    for (const std::size_t wheel : kDamageOrder)
        if (now.punctured[wheel] && !before.punctured[wheel]) {
            out.kind = Kind::Puncture;
            out.critical = true;
            out.wheel = wheel;
            return out;
        }

    const double front = std::max(now.suspension[0], now.suspension[1]);
    if (now.pull != DamagePull::None &&
        ((now.pull != before.pull && front >= 0.18) ||
         worsened(std::max(before.suspension[0], before.suspension[1]), front))) {
        out.kind = Kind::Steering;
        out.critical = front >= 0.45;
        out.wheel = now.suspension[0] >= now.suspension[1] ? 0U : 1U;
        out.pull = now.pull;
        return out;
    }
    const double bent = std::ranges::max(now.suspension);
    if (worsened(std::ranges::max(before.suspension), bent)) {
        std::size_t worst = kDamageOrder[0];
        for (const std::size_t wheel : kDamageOrder)
            if (now.suspension[wheel] > now.suspension[worst])
                worst = wheel;
        out.kind = Kind::Suspension;
        out.critical = bent >= 0.5;
        out.wheel = worst;
        return out;
    }

    // The part that this hit hurt the most
    struct Part {
        Kind kind;
        double before, now;
        double moderate, severe, jump;
    };
    const std::array<Part, 3> parts{
        {{Kind::Front, before.front, now.front, 0.25, 0.55, 0.22},
         {Kind::Rear, before.rear, now.rear, 0.25, 0.55, 0.22},
         {Kind::Side, std::max(before.left, before.right), std::max(now.left, now.right), 0.3, 0.6, 0.25}}};
    const Part* most = nullptr;
    for (const Part& part : parts)
        if (worsened(part.before, part.now, part.moderate, part.severe, part.jump) &&
            (most == nullptr ||
             std::pair(part.now - part.before, part.now) > std::pair(most->now - most->before, most->now)))
            most = &part;
    if (most == nullptr)
        return std::nullopt;
    out.kind = most->kind;
    out.critical = most->now >= most->severe;
    return out;
}

} // namespace

DamageLevel damageLevelNamed(std::string_view name) {
    return name == "full" ? DamageLevel::Full : name == "reduced" ? DamageLevel::Reduced : DamageLevel::Off;
}

bool DamageReading::anyPunctured() const {
    return std::ranges::any_of(punctured, std::identity{});
}

CarDamage::CarDamage(std::function<double()> chance, double halfLength, double halfWidth, double ahead)
    : chance_(std::move(chance)), halfLength_(halfLength), halfWidth_(halfWidth), ahead_(ahead) {}

void CarDamage::repair() {
    parts_ = {};
}

std::optional<CarDamage::Report> CarDamage::hit(const Hit& hit) {
    const Level is = levelOf(level);
    const Against& at = hit.wall ? kWall : kCar;
    if (is.scale == 0.0 || parts_.out || !(hit.speed > at.bodyFrom))
        return std::nullopt;
    const double speed = hit.speed * at.severity;
    const double forward = hit.forward - ahead_;
    Report out;
    out.zone = zoneAt(hit.left, forward, halfLength_, halfWidth_);
    const double body =
        is.scale * js::pow(js::min(1.0, js::max(0.0, (speed - at.bodyFrom) / (at.bodyFull - at.bodyFrom))),
                           at.bodyPower);
    out.severity = body;
    if (body >= kScratch) {
        double& zone = parts_.zones[static_cast<std::size_t>(out.zone)];
        zone = js::min(1.0, zone + body);
    }
    if (const auto wheel = wheelAt(hit.left, forward, halfLength_, halfWidth_)) {
        if (speed > at.suspensionFrom) {
            const double bend =
                is.scale * js::min(1.0, (speed - at.suspensionFrom) / (kSuspensionFull - at.suspensionFrom));
            if (parts_.toe[*wheel] == 0.0)
                parts_.toe[*wheel] = chance_() < 0.6 ? -1.0 : 1.0;
            parts_.suspension[*wheel] = js::min(1.0, parts_.suspension[*wheel] + bend);
            out.severity = js::max(out.severity, bend);
        }
        if (!parts_.punctured[*wheel] && speed > at.punctureFrom &&
            chance_() < js::min(0.6, (speed - at.punctureFrom) / 14.0))
            parts_.punctured[*wheel] = out.puncture = true;
    }
    const bool wheelOff = std::ranges::any_of(parts_.suspension, [](double s) { return s >= 1.0; });
    out.out = hit.speed >= is.out || wheelOff;
    parts_.out = out.out;
    if (out.out)
        parts_.why = wheelOff && hit.speed < is.out ? OutReason::Suspension
                     : hit.wall                     ? OutReason::Wall
                                                    : OutReason::Collision;
    if (out.severity < kScratch && !out.puncture && !out.out)
        return std::nullopt;
    return out;
}

bool CarDamage::pristine() const {
    const auto none = [](double x) { return x == 0.0; };
    return !parts_.out && std::ranges::all_of(parts_.zones, none) &&
           std::ranges::all_of(parts_.suspension, none) &&
           std::ranges::none_of(parts_.punctured, std::identity{});
}

double CarDamage::overall() const {
    if (parts_.out)
        return 1.0;
    const double worst = std::max(std::ranges::max(parts_.zones), std::ranges::max(parts_.suspension));
    const bool flat = std::ranges::any_of(parts_.punctured, std::identity{});
    return js::min(1.0, worst * 0.8 + (flat ? 0.25 : 0.0));
}

DamagePull CarDamage::pull() const {
    const double right = parts_.toe[1] * kBentToe * parts_.suspension[1];
    const double left = parts_.toe[0] * kBentToe * parts_.suspension[0];
    const double net = 0.5 * (right - left);
    if (std::abs(net) < 0.004)
        return DamagePull::None;
    return net > 0.0 ? DamagePull::Left : DamagePull::Right;
}

VehicleDamage CarDamage::effects() const {
    VehicleDamage out;
    // A car as new, to the last bit
    if (pristine())
        return out;
    const auto [front, rear, left, right] = parts_.zones;
    const double side = 0.5 * (left + right);
    out.frontDownforce = js::max(0.45, 1.0 - 0.4 * front - 0.12 * side);
    out.rearDownforce = js::max(0.45, 1.0 - 0.3 * rear - 0.15 * side);
    out.drag = 1.0 + 0.06 * front + 0.08 * rear + 0.05 * side;
    for (std::size_t i = 0; i < kWheels; i++) {
        out.toe[i] = parts_.toe[i] * kBentToe * parts_.suspension[i];
        out.grip[i] = (1.0 - 0.3 * parts_.suspension[i]) * (parts_.punctured[i] ? 0.45 : 1.0);
    }
    out.power = parts_.out ? 0.0 : 1.0;
    return out;
}

std::optional<DamageReading> CarDamage::reading() const {
    const auto [front, rear, left, right] = parts_.zones;
    const DamageReading out{front,     rear,       left,  right, parts_.suspension, parts_.punctured,
                            overall(), parts_.out, pull()};
    if (!(out.overall >= kLeastShown))
        return std::nullopt;
    return out;
}

std::optional<DamageAlert> DamageAlerts::update(const std::optional<DamageReading>& now, double ms) {
    if (!std::exchange(begun_, true)) {
        before_ = now;
        return std::nullopt;
    }
    if (!now) {
        before_.reset();
        lastAt_.reset();
        lastUrgency_ = 0;
        return std::nullopt;
    }
    const DamageReading before = std::exchange(before_, now).value_or(DamageReading{});
    const std::optional<DamageAlert> alert = found(before, *now);
    if (!alert)
        return std::nullopt;
    const int urgency = urgencyOf(alert->kind);
    if (lastAt_ && ms - *lastAt_ < kAlertQuietMs && urgency <= lastUrgency_)
        return std::nullopt;
    lastAt_ = ms;
    lastUrgency_ = urgency;
    return alert;
}

} // namespace lcd
