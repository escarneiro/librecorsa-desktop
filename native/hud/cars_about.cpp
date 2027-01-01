#include "hud/cars_about.hpp"

#include "core/js_text.hpp"
#include "core/jsmath.hpp"
#include "hud/race_tables.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace lcd::hud {

namespace {

/// A gap that changes by less is steady (s)
constexpr double kSteady = 0.05;

/// The radar's (m, but for the angles)
constexpr double kSeen = 30.0;
constexpr double kWhole = 8.0;
constexpr double kBeside = 8.0;
constexpr double kInPart = Radar::kCarLength * 1.2;
constexpr double kFully = Radar::kCarLength * 0.8;
/// What the driver sees ahead, and over how much of it cars fade (degrees)
constexpr double kSight = 90.0;
constexpr double kSightFades = 10.0;

/// Over the ground, where a name belongs (m)
constexpr double kRoof = 1.55;
/// Whole up to here, gone from there on (m)
constexpr double kNameWhole = 90.0;
constexpr double kNameGone = 180.0;
/// Past the picture's edges, so that names slide out of it
constexpr double kOutside = 1.2;
constexpr std::size_t kMostNames = 12;
/// How often a covered name is moved up before it is left out, and how far (px)
constexpr int kMostLifts = 2;
constexpr double kRow = 25.0;
/// Between two side by side (px)
constexpr double kApart = 4.0;
/// How much nearer one counts that kept its place (m)
constexpr double kSticky = 3.0;

/// About as wide as it is drawn (px)
double widthOf(const CarName& name) {
    constexpr double kLetter = 7.6;
    constexpr double kSmallLetter = 6.3;
    double width = 16.0 + js::min(148.0, static_cast<double>(name.label.size()) * kLetter);
    if (name.rank > 0)
        width += 5.0 + static_cast<double>(std::to_string(name.rank).size() + 1) * kSmallLetter +
                 (name.rank <= 3 ? 10.0 : 0.0);
    if (name.fastest)
        width += 5.0 + 3.0 * kSmallLetter + 12.0;
    return width;
}

double opacityAt(double distance) {
    if (distance <= kNameWhole)
        return 1.0;
    return 1.0 - (distance - kNameWhole) / (kNameGone - kNameWhole);
}

/// Of two beside the player's, whether the new one matters more
bool nearer(const Radar::Car& now, const Radar::Car& best) {
    if (now.overlap != best.overlap)
        return now.overlap > best.overlap;
    const double apart = std::abs(now.blip.x) - std::abs(best.blip.x);
    return apart != 0.0 ? apart < 0.0 : now.distance < best.distance;
}

} // namespace

SplitLine splitLine(const Split& split, bool ahead) {
    SplitLine out;
    out.car = split.car;
    out.gap = formatGap(split.gap, true);
    if (!split.grew)
        return out;
    out.change = js::toFixed(std::abs(*split.grew), 2);
    if (std::abs(*split.grew) >= kSteady)
        out.trend = (*split.grew < 0.0) == ahead ? 1 : -1;
    return out;
}

std::optional<RadarBlip> radarBlip(std::size_t car, const Vector3& place, const Quaternion& turn,
                                   const Vector3& playersPlace, const Quaternion& playersTurn) {
    const Vector3 apart = place - playersPlace;
    if (dot(apart, apart) > kSeen * kSeen)
        return std::nullopt;
    // A car's own axes: + x to its left, + z ahead
    const Quaternion back = inverted(playersTurn);
    const Vector3 from = rotated(apart, back);
    const Vector3 ahead = rotated(rotated({0.0, 0.0, 1.0}, turn), back);
    return RadarBlip{.car = car, .x = -from.x, .z = from.z, .yaw = js::atan2(-ahead.x, ahead.z)};
}

Radar radarOf(std::span<const RadarBlip> blips) {
    Radar out;
    for (const RadarBlip& blip : blips) {
        const double distance = js::hypot(blip.x, blip.z);
        if (distance > kSeen)
            continue;
        const double across = std::abs(blip.x);
        const double along = std::abs(blip.z);
        const double away = js::max(along, distance * 0.75);
        const double near = js::max(0.0, js::min(1.0, 1.0 - (away - kWhole) / (kSeen - kWhole)));
        const double angle = std::abs((js::atan2(blip.x, blip.z) * 180.0) / std::numbers::pi);
        const double aside =
            js::max(0.0, js::min(1.0, (angle - kSight * 0.5 + kSightFades * 0.5) / kSightFades));
        const double opacity = near * aside;
        if (opacity <= 0.01)
            continue;
        const int overlap = across >= kBeside ? 0 : along < kFully ? 2 : along < kInPart ? 1 : 0;
        const int side = overlap == 0 || blip.x == 0.0 ? 0 : blip.x < 0.0 ? -1 : 1;
        const std::size_t place = out.cars.size();
        out.cars.push_back(
            {.blip = blip, .distance = distance, .opacity = opacity, .overlap = overlap, .side = side});
        if (side != 0) {
            std::optional<std::size_t>& best = side < 0 ? out.left : out.right;
            if (!best || nearer(out.cars[place], out.cars[*best]))
                best = place;
        }
        out.opacity = js::max(out.opacity, opacity);
    }
    return out;
}

bool besideRange(const RadarBlip& blip) {
    return std::abs(blip.x) < kBesideRange && std::abs(blip.z) < kBesideRange + Radar::kCarLength / 2.0;
}

RadarArc radarArc(const Radar::Car& beside) {
    const double across = std::abs(beside.blip.x);
    const double shift = js::atan2(beside.blip.z, js::max(2.5, across)) * 0.45;
    const double middle = beside.side == 1 ? shift : std::numbers::pi - shift;
    constexpr double kHalf = (35.0 * std::numbers::pi) / 180.0;
    return {.radius = js::max(3.0, js::min(8.2, across)), .from = middle - kHalf, .to = middle + kHalf};
}

RadarArc farRadarArc(const Radar::Car& beside) {
    const double across = std::abs(beside.blip.x);
    const double shift = js::atan2(beside.blip.z, js::max(2.5, across)) * 0.5;
    const double middle = beside.side == 1 ? shift : std::numbers::pi - shift;
    constexpr double kHalf = (38.0 * std::numbers::pi) / 180.0;
    return {.radius = js::min(Radar::kRange * 0.8, js::max(4.0, across + Radar::kCarWidth / 2.0 + 1.5)),
            .from = middle - kHalf,
            .to = middle + kHalf};
}

std::vector<CarName> CarNames::look(std::span<const Car> cars, const View& view) {
    std::vector<CarName> seen;
    for (const Car& car : cars) {
        const Vector3 roof = car.place + Vector3{0.0, kRoof, 0.0};
        const Vector3 from = roof - view.eye;
        const double distance = length(from);
        const double ahead = dot(from, view.ahead);
        if (!(distance < kNameGone) || !(ahead > 0.0))
            continue;
        const double high = ahead * view.tangent;
        const double x = dot(from, view.right) / (high * (view.width / view.height)) + 2.0 * view.shiftX;
        const double y = dot(from, view.up) / high + 2.0 * view.shiftY;
        if (!(std::abs(x) <= kOutside) || !(std::abs(y) <= kOutside))
            continue;
        seen.push_back({.car = car.car,
                        .x = (x + 1.0) * view.width * 0.5,
                        .y = (1.0 - y) * view.height * 0.5,
                        .distance = distance,
                        .opacity = opacityAt(distance),
                        .label = car.label,
                        .rank = car.rank,
                        .fastest = car.fastest});
    }
    const auto away = [&](const CarName& name) {
        return name.distance - (kept_.contains(name.car) ? kSticky : 0.0);
    };
    std::ranges::sort(seen, [&](const CarName& a, const CarName& b) {
        const double first = away(a);
        const double second = away(b);
        return first != second ? first < second : a.car < b.car;
    });
    kept_.clear();

    struct Box {
        double left;
        double right;
        double top;
        double bottom;
    };
    std::vector<Box> taken;
    std::vector<CarName> out;
    for (CarName& name : seen) {
        if (out.size() >= kMostNames)
            break;
        const double half = widthOf(name) / 2.0 + kApart / 2.0;
        for (int lift = 0; lift <= kMostLifts; lift++) {
            const double bottom = name.y - kLift - lift * kRow;
            const Box box{name.x - half, name.x + half, bottom - kRow, bottom};
            if (std::ranges::any_of(taken, [&](const Box& other) {
                    return box.left < other.right && box.right > other.left && box.top < other.bottom &&
                           box.bottom > other.top;
                }))
                continue;
            taken.push_back(box);
            name.y -= lift * kRow;
            if (lift == 0)
                kept_.insert(name.car);
            out.push_back(std::move(name));
            break;
        }
    }
    return out;
}

std::vector<NameRank> nameRanks(const RaceState& race) {
    // In a room a car's number may be higher than there are cars
    std::size_t cars = 0;
    for (const RaceState::Standing& it : race.order)
        cars = std::max(cars, it.car + 1);
    std::vector<NameRank> out(cars);
    std::optional<double> fastest;
    for (const RaceState::Standing& it : race.order)
        if (it.best && *it.best > 0.0 && (!fastest || *it.best < *fastest))
            fastest = it.best;
    for (std::size_t i = 0; i < race.order.size(); i++) {
        const RaceState::Standing& it = race.order[i];
        out[it.car] = {static_cast<int>(i) + 1, fastest && it.best == fastest};
    }
    return out;
}

} // namespace lcd::hud
