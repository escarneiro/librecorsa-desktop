#include "sim/aerial_tour.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <numbers>
#include <optional>

namespace lcd {

namespace {

constexpr double kPerDegree = std::numbers::pi / 180.0;

// The drone: how fast along the road (m/s), how far behind and beside its place there, how high over it, and
// how far ahead of it it looks (m)
constexpr double kDroneSpeed = 24.0;
constexpr double kDroneBack = 150.0;
constexpr double kDroneSide = 70.0;
constexpr double kDroneHeight = 120.0;
constexpr double kDroneRises = 14.0;
constexpr double kDroneLooks = 45.0;
// Its heading is the road's over chords of twice this length, so many on each side and so far apart (m)
constexpr double kChord = 150.0;
constexpr int kChords = 4;
constexpr double kChordsApart = 60.0;
// It turns after the road as a person would steer it: no faster than this (rad/s), and settled when its shot
// begins. Worked out in steps (s)
constexpr double kYawRate = 0.1;
constexpr double kYawGain = 1.2;
constexpr double kYawStep = 0.25;
constexpr double kYawBefore = 6.0;

// The orbit (m, rad/s)
constexpr double kOrbitAway = 240.0;
constexpr double kOrbitHeight = 160.0;
constexpr double kOrbitRate = 0.05;

constexpr double kFieldOfView = 40.0;
constexpr double kUprightFieldOfView = 55.0;

// Corners of their own are so far apart along the road (m), and no wider than 400 m
constexpr double kCornersApart = 450.0;
constexpr std::size_t kMostCorners = 4;
constexpr double kLeastBend = 1.0 / 400.0;
/// Of a hill climb's road, not at its ends (m)
constexpr double kFromEnds = 150.0;

/// Of clear air, for which the distances above are
constexpr double kClearHaze = 0.00035;

// The title's menu on a wide screen, across the picture from -1 to 1, and how far right the picture is moved
// for it
constexpr double kMenuEnds = -0.3;
constexpr double kMovedRight = 0.32;
constexpr double kWide = 16.0 / 9.0;
constexpr double kFarthest = 6000.0;

double smooth(double x) {
    const double t = clamp(x, 0.0, 1.0);
    return t * t * (3.0 - 2.0 * t);
}

double wrapped(double x, double length) {
    return std::fmod(std::fmod(x, length) + length, length);
}

} // namespace

AerialTour::AerialTour(const Track& track) : track_(track) {
    const std::optional<PointToPoint>& hill = track.data().pointToPoint;
    const double lap = track.length();
    closed_ = !hill;
    start_ = hill ? hill->startS : 0.0;
    road_ = hill ? js::max(1.0, lap - hill->startS + hill->endS) : lap;
    spacing_ = lap / static_cast<double>(track.samples().size());

    constexpr double kNone = std::numeric_limits<double>::infinity();
    Vector3 least{kNone, 0.0, kNone};
    Vector3 most{-kNone, 0.0, -kNone};
    double height = 0.0;
    double count = 0.0;
    for (const TrackSample& it : track.samples()) {
        if (offRoad(it))
            continue;
        least = {js::min(least.x, it.position.x), 0.0, js::min(least.z, it.position.z)};
        most = {js::max(most.x, it.position.x), 0.0, js::max(most.z, it.position.z)};
        height += it.position.y;
        count++;
    }
    if (count > 0.0)
        middle_ = {(least.x + most.x) / 2.0, height / count, (least.z + most.z) / 2.0};
    findCorners();
}

bool AerialTour::offRoad(const TrackSample& sample) const {
    const std::optional<PointToPoint>& hill = track_.data().pointToPoint;
    return hill && hill->hasNoRoad(sample.s);
}

double AerialTour::distanceOf(double u) const {
    return wrapped(start_ + (closed_ ? wrapped(u, road_) : clamp(u, 0.0, road_)), track_.length());
}

double AerialTour::along(double s) const {
    const double u = wrapped(s - start_, track_.length());
    return closed_ ? u : js::min(u, road_);
}

Vector3 AerialTour::pointAt(double u) const {
    const std::vector<TrackSample>& samples = track_.samples();
    const double at = distanceOf(u) / spacing_;
    const std::size_t first = static_cast<std::size_t>(std::floor(at)) % samples.size();
    const std::size_t second = (first + 1) % samples.size();
    return lerp(samples[first].position, samples[second].position, at - std::floor(at));
}

const TrackSample& AerialTour::sampleAt(double u) const {
    const std::vector<TrackSample>& samples = track_.samples();
    return samples[static_cast<std::size_t>(js::round(distanceOf(u) / spacing_)) % samples.size()];
}

double AerialTour::highestBetween(double from, double to) const {
    double y = -std::numeric_limits<double>::infinity();
    for (double u = from; u <= to; u += spacing_)
        y = js::max(y, pointAt(u).y);
    return y;
}

double AerialTour::highestNear(const Vector3& place, double within) const {
    double y = place.y;
    for (const TrackSample& it : track_.samples()) {
        if (offRoad(it))
            continue;
        const double dx = it.position.x - place.x;
        const double dz = it.position.z - place.z;
        if (dx * dx + dz * dz < within * within)
            y = js::max(y, it.position.y);
    }
    return y;
}

void AerialTour::findCorners() {
    const std::vector<TrackSample>& samples = track_.samples();
    const auto count = static_cast<std::ptrdiff_t>(samples.size());
    const double margin = closed_ ? 0.0 : kFromEnds;
    const auto half = static_cast<std::ptrdiff_t>(js::max(1.0, js::round(30.0 / spacing_)));
    struct Bend {
        double u;
        double tightness;
    };
    std::vector<Bend> bends;
    for (std::ptrdiff_t i = 0; i < count; i++) {
        const TrackSample& here = samples[static_cast<std::size_t>(i)];
        const double u = along(here.s);
        if (!closed_ && (u < margin || u > road_ - margin || offRoad(here)))
            continue;
        double sum = 0.0;
        for (std::ptrdiff_t j = -half; j <= half; j++)
            sum += samples[static_cast<std::size_t>((i + j + count) % count)].curvature;
        bends.push_back({u, std::abs(sum) / static_cast<double>(2 * half + 1)});
    }
    std::ranges::stable_sort(bends, std::ranges::greater{}, &Bend::tightness);
    const auto farFromAll = [&](double u, double least) {
        return std::ranges::all_of(corners_, [&](double other) {
            const double d = std::abs(other - u);
            return (closed_ ? js::min(d, road_ - d) : d) >= least;
        });
    };
    for (const Bend& bend : bends) {
        if (bend.tightness < kLeastBend || corners_.size() >= kMostCorners)
            break;
        if (farFromAll(bend.u, kCornersApart))
            corners_.push_back(bend.u);
    }
    // A road with hardly a bend still has two places to circle
    if (corners_.size() < 2) {
        const double span = road_ - 2.0 * margin;
        for (const double share : {0.3, 0.7})
            if (farFromAll(margin + share * span, kCornersApart / 2.0))
                corners_.push_back(margin + share * span);
    }
    std::ranges::sort(corners_);
}

void AerialTour::restart(double s) {
    shots_.clear();
    first_ = along(s);
}

const AerialTour::Shot& AerialTour::shot(int index) {
    const auto found = shots_.find(index);
    if (found != shots_.end())
        return found->second;
    return shots_.emplace(index, index % 2 == 0 ? drone(index / 2) : orbit(index / 2)).first->second;
}

AerialTour::Shot AerialTour::drone(int round) const {
    // The first from the start, the others by the golden ratio round the lap, so that no two are the same
    constexpr double kRun = kDroneSpeed * kShot;
    double start = first_ + 60.0 + round * road_ * 0.382;
    if (!closed_) {
        const double room = js::max(0.0, road_ - kRun - 2.0 * kChord);
        start = kChord + (round == 0 ? js::min(room, js::max(0.0, first_ - kChord))
                                     : std::fmod(start / road_, 1.0) * room);
    }
    // Out over the lower side of a road on a slope; else where more of the road is clear of the menu
    double lean = 0.0;
    for (double u = start; u <= start + kRun; u += 40.0) {
        const HeightProfile& heights = sampleAt(u).heights;
        lean += heights.back() - heights.front();
    }
    constexpr double kReach = kDroneBack + kChord + kChords * kChordsApart;
    Shot right{.drone = true,
               .floor = highestBetween(start - kReach, start + kRun + kReach),
               .start = start,
               .side = 1.0,
               .yaw = planYaw(start)};
    Shot left = right;
    left.side = -1.0;
    const bool onLeft = std::abs(lean) > 30.0 ? lean > 0.0 : clearOfMenu(right) <= clearOfMenu(left);
    return onLeft ? left : right;
}

AerialTour::Shot AerialTour::orbit(int round) const {
    const double u =
        corners_.empty() ? road_ / 2.0 : corners_[static_cast<std::size_t>(round) % corners_.size()];
    Shot out;
    out.focus = pointAt(u);
    out.way = round % 2 == 0 ? 1.0 : -1.0;
    out.floor = highestNear(out.focus, kOrbitAway + 80.0);
    // From the corner's outside, so that the rest of the circuit lies beyond it, or a little round from there
    const double outside = js::atan2(out.focus.x - middle_.x, out.focus.z - middle_.z);
    out.from = outside;
    double best = -std::numeric_limits<double>::infinity();
    Shot tried = out;
    for (const double turn : {0.0, -0.7, 0.7}) {
        tried.from = outside + turn - out.way * kOrbitRate * kShot * 0.5;
        const double score = clearOfMenu(tried) - std::abs(turn) * 0.05;
        if (score > best) {
            best = score;
            out.from = tried.from;
        }
    }
    return out;
}

double AerialTour::heading(double u) const {
    double x = 0.0;
    double z = 0.0;
    for (int k = -kChords; k <= kChords; k++) {
        const double weight = kChords + 1 - std::abs(k);
        const double middle = u + k * kChordsApart;
        const Vector3 ahead = pointAt(middle + kChord);
        const Vector3 behind = pointAt(middle - kChord);
        x += (ahead.x - behind.x) * weight;
        z += (ahead.z - behind.z) * weight;
    }
    return js::atan2(x, z);
}

std::vector<float> AerialTour::planYaw(double start) const {
    std::vector<float> yaw(static_cast<std::size_t>(std::ceil(kShot / kYawStep)) + 2);
    const double ease = 1.0 - js::exp(-kYawGain * kYawStep);
    constexpr double kMost = kYawRate * kYawStep;
    double now = heading(start - kDroneSpeed * kYawBefore);
    const auto follow = [&](double t) {
        const double off = heading(start + kDroneSpeed * t) - now;
        now += clamp(js::atan2(js::sin(off), js::cos(off)) * ease, -kMost, kMost);
    };
    for (double t = -kYawBefore; t < 0.0; t += kYawStep)
        follow(t);
    for (std::size_t i = 0; i < yaw.size(); i++) {
        yaw[i] = static_cast<float>(now);
        follow(static_cast<double>(i) * kYawStep);
    }
    return yaw;
}

ShowView AerialTour::view(double time, double aspect, double haze) {
    const double t = js::max(0.0, time);
    const double index = std::floor(t / kShot);
    const double nearness = clamp(kClearHaze * 2.6 / js::max(1e-6, haze), 0.45, 1.0);
    ShowView out = viewOf(shot(static_cast<int>(index)), t - index * kShot, nearness);
    out.fieldOfViewDeg = aspect < 1.0 ? kUprightFieldOfView : kFieldOfView;
    return out;
}

double AerialTour::clearOfMenu(int index) {
    return clearOfMenu(shot(index));
}

double AerialTour::clearOfMenu(const Shot& shot) const {
    const double up = 1.0 / js::tan(kFieldOfView * 0.5 * kPerDegree);
    const double across = up / kWide;
    double framed = 0.0;
    double clear = 0.0;
    for (const double time : {1.0, kShot / 2.0, kShot - 1.0}) {
        const ShowView from = viewOf(shot, time, 1.0);
        const Vector3 back = normalized(from.position - from.lookAt);
        const Vector3 right = normalized(cross({0.0, 1.0, 0.0}, back));
        const Vector3 top = cross(back, right);
        const std::vector<TrackSample>& samples = track_.samples();
        for (std::size_t i = 0; i < samples.size(); i += 3) {
            if (offRoad(samples[i]))
                continue;
            const Vector3 to = samples[i].position - from.position;
            const double depth = -dot(to, back);
            if (!(depth > 0.0) || depth > kFarthest)
                continue;
            const double x = across * dot(to, right) / depth + kMovedRight;
            const double y = up * dot(to, top) / depth;
            if (std::abs(x) > 1.0 || std::abs(y) > 1.0)
                continue;
            framed++;
            clear += x > kMenuEnds;
        }
    }
    return framed > 0.0 ? clear / framed : 0.0;
}

ShowView AerialTour::viewOf(const Shot& shot, double time, double nearness) const {
    if (!shot.drone) {
        const double angle = shot.from + shot.way * kOrbitRate * time;
        const double away = kOrbitAway * nearness;
        const Vector3& f = shot.focus;
        return {{f.x + js::sin(angle) * away, js::max(f.y, shot.floor) + kOrbitHeight * nearness,
                 f.z + js::cos(angle) * away},
                f};
    }
    const Vector3 over = pointAt(shot.start + kDroneSpeed * time);
    const double at = js::min(time / kYawStep, static_cast<double>(shot.yaw.size()) - 1.001);
    const auto i = static_cast<std::size_t>(at);
    const double yaw = mix(shot.yaw[i], shot.yaw[i + 1], at - static_cast<double>(i));
    const double x = js::sin(yaw);
    const double z = js::cos(yaw);
    const double height = (kDroneHeight + kDroneRises * smooth(time / kShot)) * nearness;
    return {{over.x - x * kDroneBack * nearness - z * kDroneSide * nearness * shot.side,
             js::max(over.y + height, shot.floor + height * 0.6),
             over.z - z * kDroneBack * nearness + x * kDroneSide * nearness * shot.side},
            {over.x + x * kDroneLooks, over.y, over.z + z * kDroneLooks}};
}

} // namespace lcd
