#include "sim/flying_start.hpp"

#include "core/jsmath.hpp"
#include "sim/lap_ring.hpp"
#include "sim/race_start.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <limits>
#include <numbers>
#include <vector>

namespace lcd {

namespace {

// The calm road needed before the last corners, in seconds at the circuit's speed there, and in metres at
// least; and as much as is taken where there is more
constexpr double kLeastCalmSeconds = 1.1;
constexpr double kCalmSeconds = 2.0;
constexpr double kLeastCalm = 60.0;
/// The start keeps away from the corner behind it (m)
constexpr double kPastCorner = 10.0;
constexpr double kStep = 5.0;
/// The circuit's speed falls this much in a step where cars brake (km/h)
constexpr double kBraking = 0.5;
/// 1/m
constexpr double kStraight = 0.0045;
/// A bend this short that nobody brakes for isn't a corner (m)
constexpr double kKink = 20.0;
constexpr double kFarthest = 1500.0;
/// Without road calm for long enough, the longest of at least this (m); then the straightest place this near
constexpr double kSomeCalm = 40.0;
constexpr double kStraightestWithin = 200.0;
/// And how fast there (m/s), and how far the car rolls in the first second (m)
constexpr double kCrawl = 7.0;
constexpr double kCrawlRun = 15.0;

/// How long the car goes on by itself (s), and how hard it may speed up meanwhile (m/s²)
constexpr double kHandsOff = 1.0;
constexpr double kHandsOffGain = 9.81;
constexpr double kRunStep = 2.0;
constexpr double kShiftStep = 0.25;
/// A start that needs more than these is in a corner
constexpr double kMostTurn = (10.0 * std::numbers::pi) / 180.0;
constexpr double kMostShift = 2.0;
/// Between a barrier and the car, and up and down between them (m)
constexpr double kWallRoom = 0.5;
constexpr double kWallHeightRoom = 1.5;

/// Across the road from the centreline, on the level
GroundPoint across(const Track& track, double s, double offset) {
    const TrackSample sample = track.sampleAt(s);
    double size = js::hypot(sample.binormal.x, sample.binormal.z);
    if (size == 0.0)
        size = 1.0;
    return {sample.position.x + (sample.binormal.x / size) * offset,
            sample.position.z + (sample.binormal.z / size) * offset};
}

double squaredDistance(GroundPoint p, const WallFace& face) {
    const double ax = static_cast<double>(face.ax);
    const double az = static_cast<double>(face.az);
    const double dx = static_cast<double>(face.bx) - ax;
    const double dz = static_cast<double>(face.bz) - az;
    const double size = dx * dx + dz * dz;
    const double t =
        size > 0.0 ? js::max(0.0, js::min(1.0, ((p.x - ax) * dx + (p.z - az) * dz) / size)) : 0.0;
    const double x = p.x - (ax + t * dx);
    const double z = p.z - (az + t * dz);
    return x * x + z * z;
}

struct Way {
    double x;
    double z;
};

GroundPoint onCar(GroundPoint centre, Way ahead, double along, double toRight) {
    return {centre.x + ahead.x * along - ahead.z * toRight, centre.z + ahead.z * along + ahead.x * toRight};
}

bool clearOf(const Walls& walls, GroundPoint centre, double height, Way ahead, const StartFootprint& car) {
    const double radius = js::hypot(js::max(car.front, car.rear), car.halfWidth) + kWallRoom + 0.5;
    std::array<const WallFace*, 256> near{};
    const std::size_t n = walls.near(centre, radius, near);
    const auto touches = [&](GroundPoint p, const WallFace& face) {
        return squaredDistance(p, face) < kWallRoom * kWallRoom;
    };
    for (std::size_t i = 0; i < n; i++) {
        const WallFace& face = *near[i];
        if (height < static_cast<double>(face.low) - kWallHeightRoom ||
            height > static_cast<double>(face.high) + kWallHeightRoom)
            continue;
        if (touches(centre, face))
            return false;
        for (const double along : {car.front, 0.0, -car.rear})
            for (const double side : {-car.halfWidth, car.halfWidth})
                if (touches(onCar(centre, ahead, along, side), face))
                    return false;
    }
    return true;
}

/// How far the car runs straight on before it leaves the asphalt or nears a barrier, up to `run` (m)
double cleanRun(const Track& track, Ground* ground, const Walls* walls, double s, const StartPlace& from,
                const StartFootprint& car, double run) {
    const Way ahead{js::sin(from.heading), js::cos(from.heading)};
    double clean = 0.0;
    for (double d = 0.0; d <= run + 1e-6; d += kRunStep) {
        const double height = track.sampleAt(s + d).position.y;
        const GroundPoint centre{from.at.x + ahead.x * d, from.at.z + ahead.z * d};
        if (ground)
            for (const double along : {car.front, -car.rear})
                for (const double side : {-car.halfWidth, car.halfWidth}) {
                    GroundHit hit;
                    if (!ground->at(onCar(centre, ahead, along, side), height + 3.0, hit) ||
                        (hit.surface != Surface::Road && hit.surface != Surface::Kerb))
                        return clean;
                }
        if (walls && !clearOf(*walls, centre, height + 0.5, ahead, car))
            return clean;
        clean = js::min(run, d);
    }
    return run;
}

} // namespace

FlyingStart flyingStart(const Track& track) {
    const double length = track.length();
    // `d` is metres before the line
    const auto at = [&](double d) { return track.sampleAt(length - d); };
    const auto brakes = [&](double d) { return at(d - kStep).plannedSpeed < at(d).plannedSpeed - kBraking; };
    const double farthest = js::min(kFarthest, length / 2.0);
    const auto n = static_cast<std::size_t>(std::floor(farthest / kStep));
    const auto placeOf = [](std::size_t i) { return static_cast<double>(i + 1) * kStep; };
    /// In a corner or braking for one
    std::vector<bool> busy;
    for (std::size_t i = 0; i <= n; i++)
        busy.push_back(brakes(placeOf(i)) || std::abs(at(placeOf(i)).curvature) > kStraight);
    for (std::size_t i = 0; i <= n;) {
        if (!busy[i]) {
            i++;
            continue;
        }
        std::size_t j = i;
        bool braking = false;
        for (; j <= n && busy[j]; j++)
            braking = braking || brakes(placeOf(j));
        if (!braking && static_cast<double>(j - i) * kStep <= kKink && i > 0 && j <= n)
            for (std::size_t k = i; k < j; k++)
                busy[k] = false;
        i = j;
    }
    const auto calmFor = [&](double seconds, double d) {
        return js::max(kLeastCalm, (seconds * at(d).plannedSpeed) / 3.6);
    };
    std::size_t i = 0;
    while (i <= n && !busy[i])
        i++;
    if (i > n)
        return {length - js::min(farthest, calmFor(kCalmSeconds, 0.0)), {}};

    struct Calm {
        double entry;
        double metres;
        double share;
    };
    std::optional<Calm> best;
    while (i <= n) {
        while (i <= n && busy[i])
            i++;
        const double entry = placeOf(i - 1);
        const std::size_t from = i;
        while (i <= n && !busy[i])
            i++;
        const double calm = static_cast<double>(i - from) * kStep - (i <= n ? kPastCorner : 0.0);
        const double needed = calmFor(kLeastCalmSeconds, entry);
        if (calm >= needed)
            return {length - entry - js::min(calm, calmFor(kCalmSeconds, entry)), {}};
        if (calm >= kSomeCalm && (!best || calm / needed > best->share))
            best = {entry, calm, calm / needed};
    }
    if (best)
        return {length - best->entry - best->metres, {}};

    const auto bendAhead = [&](double d) {
        double most = 0.0;
        for (double k = 0.0; k <= kCrawlRun; k += kStep)
            most = js::max(most, std::abs(at(d - k).curvature));
        return most;
    };
    double straightest = kSomeCalm;
    for (double d = straightest; d <= js::min(kStraightestWithin, length / 3.0); d += kStep)
        if (bendAhead(d) < bendAhead(straightest) - 1e-4)
            straightest = d;
    return {length - straightest, kCrawl};
}

namespace {

struct RunUp {
    double s;
    std::optional<double> corner;
};

/// The final straight, or as much of it as a car needs
RunUp runUp(const Track& track) {
    constexpr double kRunUp = 450.0;
    // A slower stretch than this on a fast straight is the last corner, or one where the speed rises towards
    // the line's (km/h)
    constexpr double kSlow = 200.0;
    constexpr double kRises = 1.0;
    // From the corner's exit (m)
    constexpr double kAfter = 20.0;
    constexpr double kBefore = 5.0;
    constexpr double kLeast = 40.0;
    constexpr double kNoStraight = 25.0;
    const double length = track.length();
    const auto at = [&](double d) { return track.sampleAt(length - d); };
    const double atLine = at(kStep).plannedSpeed;
    double straight = 0.0;
    double before = atLine;
    for (double d = kStep; d <= kRunUp; d += kStep) {
        const TrackSample here = at(d);
        if (std::abs(here.curvature) > kStraight ||
            (atLine >= kSlow ? here.plannedSpeed < kSlow : here.plannedSpeed > before + kRises))
            break;
        before = here.plannedSpeed;
        straight = d;
    }
    if (straight >= kRunUp)
        return {length - kRunUp, {}};
    if (straight >= kNoStraight)
        return {length - js::max(js::min(kLeast, straight - kBefore), straight - kAfter),
                length - straight - kBefore};
    // The line is in a corner, or just after one: the straightest place near it
    constexpr double kFrom = 15.0;
    double best = kAfter;
    double least = std::numeric_limits<double>::infinity();
    for (double d = kFrom; d <= kLeast; d += kStep) {
        const double bend = std::abs(at(d).curvature);
        if (bend < least - 1e-4) {
            least = bend;
            best = d;
        }
    }
    return {length - best, length - best};
}

} // namespace

double rollingAside(std::size_t slot) {
    return slot == 0 ? 0.0 : slot % 2 == 1 ? -2.6 : 2.6;
}

RollingStart rollingStart(const Track& track, std::size_t cars) {
    // The first car this far before the line at most, and the others so far apart; nobody in a hairpin, but
    // for that nobody farther back than this (m)
    constexpr double kLead = 165.0;
    constexpr double kApart = 14.0;
    constexpr double kBack = 120.0;
    constexpr double kHairpin = 0.03;
    const double length = track.length();
    const auto bends = [&](double s) {
        for (double d = -10.0; d <= 10.0; d += kStep)
            if (std::abs(track.sampleAt(wrap(s + d, length)).curvature) > kHairpin)
                return true;
        return false;
    };
    const RunUp from = runUp(track);
    const double toLine = wrap(length - from.s, length);
    const double first = length - js::min(toLine > 0.0 ? toLine : kLead, kLead);
    RollingStart out{.corner = from.corner, .places = {}};
    double s = first;
    for (std::size_t i = 0; i < cars; i++) {
        if (i > 0) {
            s -= kApart;
            // Not round the whole of a short lap
            for (double back = 0.0; back < kBack && first - s < length / 2.0 && bends(s); back += kStep)
                s -= kStep;
        }
        out.places.push_back(wrap(s, length));
    }
    return out;
}

double rollingSpeed(const Track& track, const RollingStart& start, const std::function<double(double)>& own) {
    /// Out of a corner (m/s²)
    constexpr double kGains = 0.5 * 9.81;
    const double length = track.length();
    // With something in reserve. The web's own ceiling here is far over any formation's speed
    const auto within = [&](double s, double limit) { return 0.9 * js::min(own(s), limit / 3.6); };
    const double exit =
        start.corner ? within(*start.corner, track.sampleAt(*start.corner).plannedSpeed) : 0.0;
    const std::optional<PitLaneData>& pits = track.data().pitLane;
    double speed = formationLimit(pits ? pits->limitKmh : std::nullopt);
    for (const double s : start.places) {
        const TrackSample here = track.sampleAt(s);
        const double bend = js::max(1e-4, std::abs(here.curvature));
        speed = js::min(speed, js::min(within(s, here.brakingLimit), (0.9 * here.plannedSpeed) / 3.6));
        speed = js::min(speed, std::sqrt(9.81 / bend));
        if (start.corner)
            speed =
                js::min(speed, std::sqrt(exit * exit +
                                         2.0 * kGains * js::max(0.0, wrapHalf(s - *start.corner, length))));
    }
    return speed;
}

StartPlace startPlace(const Track& track, Ground* ground, const Walls* walls, double s, const StartCar& car) {
    const Vector3 along = track.sampleAt(s).tangent;
    const double line = car.line(s);
    const StartPlace onLine{across(track, s, line), js::atan2(along.x, along.z)};
    const double run = car.speed * kHandsOff + 0.5 * kHandsOffGain * kHandsOff * kHandsOff;
    if ((!ground && !walls) || !(run > 0.0))
        return onLine;
    const auto clean = [&](const StartPlace& from) {
        return cleanRun(track, ground, walls, s, from, car.footprint, run);
    };
    StartPlace best = onLine;
    double bestRun = clean(onLine);
    if (bestRun >= run)
        return onLine;
    // At its line ahead, or at the centreline where a barrier is near that
    std::vector<double> aims{car.line(s + run)};
    if (walls)
        aims.push_back(0.0);
    const double toCentre = line > 0.0 ? -1.0 : 1.0;
    const double mostShift = js::max(kMostShift, walls ? std::abs(line) : 0.0);
    for (const double aim : aims) {
        const GroundPoint to = across(track, s + run, aim);
        for (int k = 0; k * kShiftStep <= mostShift + 1e-9; k++) {
            const double shift = k * kShiftStep;
            for (const double side : {toCentre, -toCentre}) {
                // Unmoved once; away from the centre no farther than `kMostShift`
                if (side != toCentre && (k == 0 || shift > kMostShift + 1e-9))
                    continue;
                const double offset = line + (k == 0 ? 0.0 : side) * shift;
                if (k > 0 && (offset < car.low || offset > car.high))
                    continue;
                const GroundPoint at = across(track, s, offset);
                const StartPlace tried{at, js::atan2(to.x - at.x, to.z - at.z)};
                const double turn = tried.heading - onLine.heading;
                if (std::abs(js::atan2(js::sin(turn), js::cos(turn))) > kMostTurn)
                    continue;
                const double got = clean(tried);
                if (got >= run)
                    return tried;
                if (got > bestRun + 0.5) {
                    bestRun = got;
                    best = tried;
                }
            }
        }
    }
    // Only a barrier is worth leaving the line for without a clean run
    const bool blocked = walls && cleanRun(track, nullptr, walls, s, onLine, car.footprint, run) < run;
    return blocked ? best : onLine;
}

} // namespace lcd
