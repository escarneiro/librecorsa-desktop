#include "sim/racecraft.hpp"

#include "core/jsmath.hpp"
#include "sim/vehicle_parts.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <vector>

namespace lcd {

namespace {

/// More than a car's width that a way through needs (m)
constexpr double kSqueeze = 0.3;
/// How far a driver moves across to cover (m)
constexpr double kCoverReach = 2.9;

/// From a blocked side to the middle of the car that goes past it
double clearOf(double width) {
    return 0.5 * kRacerWidth + js::min(0.8, 0.5 * (width - kRacerWidth));
}

double within(double x, double most) {
    return js::max(-most, js::min(most, x));
}

} // namespace

bool alongside(bool before, double ahead, double right) {
    const double along = std::abs(ahead);
    const double across = std::abs(right);
    if (before)
        return along < 1.1 * kRacerLength && across < kRacerWidth + 2.4;
    return along < 0.85 * kRacerLength && across < kRacerWidth + 1.6;
}

bool ownsCorner(double ahead, double mine, double other, double inside) {
    return inside != 0.0 && js::sign(mine - other) == js::sign(inside) && ahead <= 0.5 * kRacerLength;
}

double brakingDistance(double from, double to, double braking) {
    if (to >= from)
        return 0.0;
    return (from * from - to * to) / (2.0 * js::max(1.0, braking));
}

bool canPass(const PassChance& of) {
    if (!std::isfinite(of.corner))
        return true;
    const double untilBraking = js::max(0.0, of.corner - of.braking);
    const double closing = of.closing > 0.2 ? of.closing : 0.0;
    const double made =
        (closing * untilBraking) / js::max(1.0, of.speed) + of.share * js::max(0.0, of.gained);
    return made > js::max(0.0, of.gap) && made > 0.0;
}

bool crawls(double speed, double own) {
    return speed < js::max(0.35 * own, js::min(8.0, 0.55 * own));
}

double blockedHalf(double heading) {
    const double turned = std::abs(js::sin(heading));
    return 0.5 * (kRacerWidth * (1.0 - turned) + kRacerLength * turned) + 0.4;
}

std::optional<FreeRoad> wayPast(std::span<const Blocked> cars, double halfRoad, double line) {
    if (cars.empty())
        return std::nullopt;
    if (cars.size() == 1) {
        const auto& [at, half] = cars.front();
        const double toRight = halfRoad - (at + half);
        const double toLeft = at - half + halfRoad;
        const bool right = toRight >= toLeft;
        const double width = js::min(2.0 * halfRoad, right ? toRight : toLeft);
        if (width < kRacerWidth + kSqueeze)
            return std::nullopt;
        const double clear = clearOf(width);
        return FreeRoad{
            .lateral =
                within(right ? js::max(line, at + half + clear) : js::min(line, at - half - clear), halfRoad),
            .width = width};
    }
    std::vector<Blocked> sorted(cars.begin(), cars.end());
    std::ranges::stable_sort(sorted, {}, [](const Blocked& car) { return car.at - car.half; });
    struct Gap {
        double from = 0.0;
        double to = 0.0;
        // Up to the road's edge
        bool leftmost = false;
        bool rightmost = false;
    } best;
    const auto offer = [&best](const Gap& gap) {
        if (gap.to - gap.from > best.to - best.from)
            best = gap;
    };
    double from = -halfRoad;
    bool leftmost = true;
    for (const auto& [at, half] : sorted) {
        if (at - half > from)
            offer({from, js::min(at - half, halfRoad), leftmost, false});
        if (at + half > from) {
            from = at + half;
            leftmost = false;
        }
    }
    if (from < halfRoad)
        offer({from, halfRoad, leftmost, true});
    const double width = best.to - best.from;
    if (width < kRacerWidth + kSqueeze)
        return std::nullopt;
    const double clear = clearOf(width);
    const double left = best.leftmost ? best.from : best.from + clear;
    const double right = best.rightmost ? best.to : best.to - clear;
    return FreeRoad{.lateral = js::max(left, js::min(right, line)), .width = width};
}

double travelled(double speed, double gaining, double seconds) {
    const double v = js::max(0.0, speed);
    if (gaining < 0.0 && v + gaining * seconds < 0.0)
        return (v * v) / (2.0 * -gaining);
    return v * seconds + 0.5 * gaining * seconds * seconds;
}

double attackSide(const AttackChoice& of) {
    const auto room = [&of](double side) { return side > 0.0 ? of.roomRight : of.roomLeft; };
    if (of.inside != 0.0 && std::isfinite(of.corner) && of.corner < of.braking + 240.0) {
        const double inside = of.inside > 0.0 ? 1.0 : -1.0;
        if (room(inside) >= of.spacing + 0.4)
            return inside;
        if (room(-inside) >= of.spacing)
            return -inside;
        return room(inside) >= room(-inside) ? inside : -inside;
    }
    if (std::abs(of.offset) > 0.7) {
        const double now = of.offset > 0.0 ? 1.0 : -1.0;
        if (room(now) >= of.spacing + 1.0)
            return now;
    }
    return of.roomRight >= of.roomLeft ? 1.0 : -1.0;
}

double coverAt(const Cover& of) {
    const double strength = js::max(0.0, js::min(1.0, of.strength));
    const double edge = js::max(0.5, of.halfRoad - 0.35);
    const double from = of.inStartLane ? of.mine : of.line;
    if (strength <= 0.0)
        return within(from, edge);
    const double attacked = of.attacker - of.mine;
    const double most = kCoverReach * strength;
    if (of.inside != 0.0 && !of.inStartLane) {
        // The inside, whatever the attacker pretends
        const double side = js::sign(of.inside);
        const double toInside = js::max(0.0, side * (side * js::max(0.0, edge - 1.1) - from));
        double moves = js::min(toInside, js::max(most, toInside * (0.65 + 0.35 * strength)));
        if (js::sign(attacked) == side && std::abs(attacked) > 0.6)
            moves = js::min(toInside, js::max(moves, std::abs(attacked) + 0.6));
        return within(from + side * moves, edge);
    }
    const bool shows = std::abs(attacked) > 0.8;
    const double side = shows ? js::sign(attacked) : orElse(of.inside, 1.0);
    return within(from + side * (shows ? js::min(std::abs(attacked), most) : most), edge);
}

bool canStillCover(double gap, double closing) {
    return gap > 0.6 * kRacerLength + 0.8 * js::max(0.0, closing);
}

BatteryUse batteryUse(const BatteryChoice& of) {
    // Below the one it saves, until it is over the other
    constexpr double kEmpty = 0.18;
    constexpr double kBack = 0.28;
    // Alone it saves below this, and goes on up to the other
    constexpr double kAlone = 0.45;
    constexpr double kAloneUntil = 0.55;
    /// s
    constexpr double kHolds = 2.0;
    const double charge = std::isfinite(of.charge) ? clamp(of.charge, 0.0, 1.0) : 1.0;
    const bool saves = of.before == BatteryUse::Saves;
    if (of.flagged || charge <= kEmpty || (saves && charge < kBack))
        return BatteryUse::Saves;
    const BatteryUse wanted = of.fights                                             ? BatteryUse::Attacks
                              : of.alone && charge < (saves ? kAloneUntil : kAlone) ? BatteryUse::Saves
                                                                                    : BatteryUse::Even;
    return wanted != of.before && of.since < kHolds ? of.before : wanted;
}

double pressureFrom(double gap, double closing) {
    if (!std::isfinite(gap) || gap <= 0.0 || gap >= 24.0 || closing < -2.5)
        return 0.0;
    const double near = js::max(0.0, js::min(1.0, 1.0 - gap / 24.0));
    const double pushing = js::max(0.65, js::min(1.25, 0.65 + 0.12 * js::max(0.0, closing)));
    return js::max(0.0, js::min(1.0, near * pushing));
}

std::optional<Slip> slipUnder(const UnderPressure& of, double seconds, double now, Dice& dice) {
    if (seconds <= 0.0 || of.pressure <= 0.15 || of.speed < 16.0)
        return std::nullopt;
    const double unskilled = js::max(0.0, js::min(1.4, (95.0 - of.skill) / 65.0));
    if (unskilled <= 0.0)
        return std::nullopt;
    const double nerves = js::max(0.05, 1.0 - js::max(0.0, js::min(1.0, of.steadiness)));
    const double rate = 0.045 * of.pressure * nerves * unskilled;
    if (dice() >= 1.0 - js::exp(-rate * seconds))
        return std::nullopt;

    Slip out{.from = now};
    if (of.braking && of.cornerNear && of.speed > 28.0 && of.inside != 0.0)
        out.kind = Slip::Kind::Lockup;
    else if (of.inCorner && of.inside != 0.0)
        out.kind = Slip::Kind::MissedApex;
    else if (of.leavingCorner && of.speed > 18.0)
        out.kind = Slip::Kind::ExitSnap;
    else
        return std::nullopt;
    out.severity = js::max(0.25, js::min(1.0, (0.45 + 0.55 * dice()) * of.costs * (0.7 + 0.3 * of.pressure)));
    const double chance = dice();
    out.seconds = out.kind == Slip::Kind::Lockup       ? 1.1 + 0.6 * chance
                  : out.kind == Slip::Kind::MissedApex ? 0.9 + 0.5 * chance
                                                       : 0.45 + 0.3 * chance;
    out.inside = of.inside != 0.0 ? js::sign(of.inside) : dice() < 0.5 ? 1.0 : -1.0;
    return out;
}

std::optional<Slip::Now> Slip::at(double now) const {
    const double part = (now - from) / js::max(0.1, seconds);
    if (part < 0.0 || part >= 1.0)
        return std::nullopt;
    const double swell = js::sin(std::numbers::pi * part);
    if (kind == Kind::Lockup)
        return Now{.pace = 1.0 - (0.03 + 0.04 * severity) * swell,
                   .right = -inside * (0.85 + 0.75 * severity) * swell};
    if (kind == Kind::MissedApex)
        return Now{.pace = 1.0 - (0.02 + 0.03 * severity) * swell,
                   .right = -inside * (0.65 + 0.65 * severity) * swell};
    return Now{.pace = 1.0 - (0.05 + 0.06 * severity) * swell,
               .right =
                   inside * (0.25 + 0.35 * severity) * js::sin(std::numbers::pi * 2.0 * part) * (1.0 - part)};
}

double tightness(double halfRoad, double bend, double speed) {
    const double narrow = js::max(0.0, js::min(1.0, (6.5 - halfRoad) / (6.5 - 3.6)));
    if (narrow <= 0.0)
        return 0.0;
    const double slow = js::max(0.0, js::min(1.0, (38.0 - speed) / (38.0 - 16.0)));
    const double turns = js::max(0.0, js::min(1.0, (bend - 1.0 / 110.0) / (1.0 / 35.0 - 1.0 / 110.0)));
    return narrow * js::max(slow, turns);
}

void IncidentHeat::note(double weight) {
    if (weight > 0.0)
        heat_ = js::min(6.0, heat_ + weight);
}

void IncidentHeat::cool(double seconds) {
    if (heat_ <= 0.0)
        return;
    heat_ *= js::exp(-seconds / 90.0);
    if (heat_ < 1e-4)
        heat_ = 0.0;
}

double IncidentHeat::caution() const {
    return 0.16 * js::max(0.0, js::min(1.0, heat_ / 4.5));
}

bool startsCutBack(const CutBackChance& of) {
    if (of.inside == 0.0 || !std::isfinite(of.corner) || of.corner <= 15.0 || of.corner > of.braking + 140.0)
        return false;
    // Only where the inside is shut, and the corner slow enough to come back
    if (of.cornerSpeed >= 44.0 || of.insideRoom >= of.spacing + 0.4 || of.outsideRoom < of.spacing)
        return false;
    if (of.gap <= kRacerLength * 1.1 || of.gap >= 22.0)
        return false;
    return of.skill >= 55.0 && of.liking > 0.5;
}

CutBack cutBack(const CutBackPlace& of) {
    const double edge = js::max(0.5, of.halfRoad - 0.5);
    const double inside = of.inside >= 0.0 ? 1.0 : -1.0;
    if (of.wide && !of.inCorner && of.corner > 25.0) {
        const double door = -inside * js::max(0.0, of.halfRoad - 1.1);
        const double clear = of.ahead - inside * js::max(of.spacing, 2.6);
        return {.wide = true,
                .lateral = within(inside < 0.0 ? js::max(door, clear) : js::min(door, clear), edge),
                .pace = 0.985};
    }
    double aim = inside * js::max(0.0, of.halfRoad - 1.4);
    if (of.gap < kRacerLength * 1.4 && std::abs(aim - of.ahead) < of.spacing)
        if (const double clear = of.ahead + inside * of.spacing; std::abs(clear) <= edge)
            aim = clear;
    return {.wide = false, .lateral = within(aim, edge), .pace = 1.025};
}

double followingSpeed(double speed, double gaining, double gap, const FollowBrakes& brakes) {
    // Fades with the distance: far behind there is time to see it brake
    constexpr double kFar = 25.0;
    const double braking = js::max(0.0, -gaining);
    const double ahead = js::max(0.0, speed);
    const double grip = clamp(brakes.now / js::max(1.0, brakes.dry), 0.3, 1.0);
    const double wet = clamp((1.0 - grip) / 0.55, 0.0, 1.0);
    const double close = js::max(0.0, js::min(1.0, (kFar - gap) / js::max(5.0, kFar - 5.0)));
    const double hard = 5.0 * grip;
    const double spare = 2.5 + 2.5 * wet + (braking > hard ? (0.12 + 0.12 * wet) * ahead * close : 0.0);
    const double tow = js::max(0.0, brakes.lostToTow);
    const double harder = js::max(0.5, 6.0 * grip - tow);
    const double soon = js::max(0.0, ahead - (0.2 + 0.15 * wet) * braking * close) +
                        std::sqrt(2.0 * harder * js::max(0.0, gap - spare));
    if (braking <= hard)
        return soon;
    // Both on their brakes: this car stops in the gap and the way that the other still makes
    const double room = 2.0 * js::max(1.0, brakes.now - tow) * js::max(0.0, gap - spare);
    const double longer = 1.0 + ((brakes.dry >= 28.0 ? 0.3 : 0.25) + 0.2 * wet);
    return js::min(soon, std::sqrt(js::max(0.0, (room + ahead * ahead) / longer)));
}

GiveWay giveWay(const Lapper& to) {
    const double edge = js::max(0.5, to.halfRoad - 0.35);
    const double between = to.mine - to.lateral;
    double side = 1.0;
    if (to.inside != 0.0)
        side = -js::sign(to.inside);
    else if (std::abs(between) > 0.7)
        side = js::sign(between);
    else
        side = edge - to.line >= to.line + edge ? 1.0 : -1.0;
    GiveWay out;
    out.lateral = within(to.line + side * (to.inside != 0.0 ? 2.6 : 2.9), edge);
    out.pace = to.gap <= 28.0 ? 0.86 : to.gap <= 55.0 ? 0.91 : 0.96;
    if (to.gap <= 26.0 && !(std::abs(between) < kRacerWidth + 0.5))
        out.cap = js::max(15.0, to.speed - 3.0);
    return out;
}

} // namespace lcd
