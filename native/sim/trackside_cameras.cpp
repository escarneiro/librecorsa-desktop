#include "sim/trackside_cameras.hpp"

#include "sim/chase_camera.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>

namespace lcd {

namespace {

constexpr double kApart = 280.0;
constexpr double kFewest = 14.0;
constexpr double kMost = 20.0;
/// How much of the car's way the rails are as long as
constexpr double kRailsShare = 0.55;
constexpr double kOffset = 32.0;
constexpr std::array kHeights{4.5, 5.5, 6.5};
/// A station moves this far to where the road bends most, and is outside the bend of this much of it (m)
constexpr double kBendSearch = 60.0;
constexpr double kBendReach = 80.0;
constexpr double kStraight = 0.05;
/// Another station comes on air once it is this much nearer (m)
constexpr double kNearer = 40.0;

/// Half of what the picture shows upwards at the car (m)
constexpr double kHalfPicture = 7.5;
constexpr double kNarrowest = 18.0;
constexpr double kWidest = 24.0;
constexpr double kZoomEase = 0.5;
constexpr double kKerbNarrower = 3.0;
constexpr double kKerbIn = 0.12;
constexpr double kKerbOut = 0.35;
constexpr double kLookEase = 0.15;
/// It looks where the car will be in this long (s)
constexpr double kLookAhead = 0.15;
constexpr double kLookHeight = 0.6;
constexpr double kLongestStep = 0.1;
constexpr double kDegrees = 180.0 / std::numbers::pi;

/// What is this near the car blocks nothing: its own surroundings
constexpr double kAroundCar = 6.0;
constexpr double kRoofHeight = 1.2;
/// So many places of a stretch are looked at
constexpr int kLooks = 9;
constexpr double kLeastClear = 0.6;
/// How far up the ground is looked for, over a camera inside a bank
constexpr double kBuriedReach = 60.0;

/// Where else a station may stand: on its side of the road (1) or the other, how far off, and how much
/// higher. In the order they are tried.
struct Place {
    double side;
    double offset;
    double higher;
};
constexpr std::array<Place, 15> kElsewhere{{{-1, kOffset, 0},
                                            {1, 20, 0},
                                            {-1, 20, 0},
                                            {1, 20, 8},
                                            {-1, 20, 8},
                                            {1, 14, 14},
                                            {-1, 14, 14},
                                            {1, kOffset, 10},
                                            {-1, kOffset, 10},
                                            {1, 10, 6},
                                            {-1, 10, 6},
                                            {1, 9, 12},
                                            {-1, 9, 12},
                                            {1, 7, 20},
                                            {-1, 7, 20}}};

double wrapped(double s, double lap) {
    return std::fmod(std::fmod(s, lap) + lap, lap);
}

/// Three.js's CubicPoly for uneven steps, along one axis
double between(double p0, double p1, double p2, double p3, double dt0, double dt1, double dt2, double t) {
    double t1 = (p1 - p0) / dt0 - (p2 - p0) / (dt0 + dt1) + (p2 - p1) / dt1;
    double t2 = (p2 - p1) / dt1 - (p3 - p1) / (dt1 + dt2) + (p3 - p2) / dt2;
    t1 *= dt1;
    t2 *= dt1;
    const double c2 = -3.0 * p1 + 3.0 * p2 - 2.0 * t1 - t2;
    const double c3 = 2.0 * p1 - 2.0 * p2 + t1 + t2;
    const double square = t * t;
    return p1 + t1 * t + c2 * square + c3 * (square * t);
}

/// A critically damped spring behind what went straight from `from` to `to`: the exact step
double follow(double now, double& velocity, double from, double to, double ease, double h) {
    const double omega = 2.0 / ease;
    const double decay = js::exp(-omega * h);
    const double behind = 2.0 / omega;
    const double u = (to - from) / h;
    const double w0 = now - from + u * behind;
    const double b = velocity - u + omega * w0;
    const double w = w0 + b * h;
    velocity = u + (b - omega * w) * decay;
    return to - u * behind + w * decay;
}

} // namespace

Vector3 TracksideStations::Rails::at(double share) const {
    const std::size_t last = points.size() - 1;
    const double p = static_cast<double>(last) * share;
    std::size_t i = static_cast<std::size_t>(p);
    double t = p - static_cast<double>(i);
    if (i >= last) {
        i = last - 1;
        t = 1.0;
    }
    const Vector3& p1 = points[i];
    const Vector3& p2 = points[i + 1];
    // On in the same way beyond the ends
    const Vector3 p0 = i > 0 ? points[i - 1] : points[0] - points[1] + points[0];
    const Vector3 p3 = i + 2 <= last ? points[i + 2] : points[last] - points[last - 1] + points[last];
    const auto step = [](const Vector3& a, const Vector3& b) { return js::pow(lengthSquared(a - b), 0.25); };
    double dt0 = step(p0, p1), dt1 = step(p1, p2), dt2 = step(p2, p3);
    // On a short lap two of them may be the same place
    constexpr double kNone = 1e-4;
    if (dt1 < kNone)
        dt1 = 1.0;
    if (dt0 < kNone)
        dt0 = dt1;
    if (dt2 < kNone)
        dt2 = dt1;
    return {between(p0.x, p1.x, p2.x, p3.x, dt0, dt1, dt2, t),
            between(p0.y, p1.y, p2.y, p3.y, dt0, dt1, dt2, t),
            between(p0.z, p1.z, p2.z, p3.z, dt0, dt1, dt2, t)};
}

TracksideStations::TracksideStations(const Track& track) : lap_(track.length()) {
    const double count = std::clamp(js::round(lap_ / kApart), kFewest, kMost);
    const double step = lap_ / static_cast<double>(track.samples().size());
    stations_.resize(static_cast<std::size_t>(count));
    for (std::size_t k = 0; k < stations_.size(); k++) {
        Station& station = stations_[k];
        const double middle = ((static_cast<double>(k) + 0.5) * lap_) / count;
        station.s = middle;
        double most = -1.0;
        for (double o = -kBendSearch; o <= kBendSearch; o += step)
            if (const double bend = std::abs(sampleAt(track, middle + o).curvature); bend > most) {
                most = bend;
                station.s = wrapped(middle + o, lap_);
            }
        double turn = 0.0;
        for (double o = -kBendReach; o <= kBendReach; o += step)
            turn += sampleAt(track, station.s + o).curvature * step;
        // From the left of a bend to the right; along straights, from one side and the other
        station.side = turn > kStraight ? -1.0 : turn < -kStraight ? 1.0 : k % 2 == 0 ? -1.0 : 1.0;
        station.height = kHeights[k % kHeights.size()];
        station.rails = railsAt(track, station.s, station.side, kOffset, station.height);
    }
}

const TrackSample& TracksideStations::sampleAt(const Track& track, double s) const {
    const std::vector<TrackSample>& samples = track.samples();
    const double step = lap_ / static_cast<double>(samples.size());
    return samples[static_cast<std::size_t>(js::round(wrapped(s, lap_) / step)) % samples.size()];
}

TracksideStations::Rails TracksideStations::railsAt(const Track& track, double s, double side, double offset,
                                                    double height) const {
    const double half = halfStretch() * kRailsShare;
    Rails out;
    for (std::size_t j = 0; j < out.points.size(); j++) {
        const double along =
            s - half + (static_cast<double>(j) * 2.0 * half) / static_cast<double>(out.points.size() - 1);
        const TrackSample& sample = sampleAt(track, along);
        out.points[j] = sample.position + sample.binormal * (side * offset);
        out.points[j].y += height;
    }
    return out;
}

double TracksideStations::clearShare(const Track& track, const SightLines& sight, const Rails& rails,
                                     double s, double needed) const {
    // Under the ground, a look straight up meets that from below, where it isn't drawn. A bridge or a roof is
    // drawn from below, or looks down.
    for (const Vector3& point : rails.points)
        if (const auto above = sight.nearest(point, {0.0, 1.0, 0.0}, kBuriedReach);
            above && above->distance < kBuriedReach && above->unseen && above->normal.y > 0.7)
            return 0.0;
    constexpr double total = kLooks * 2;
    double clear = 0.0;
    double done = 0.0;
    for (int i = 0; i < kLooks; i++) {
        // The car there, and the camera where it is then
        const double share = static_cast<double>(i) / (kLooks - 1);
        const Vector3 from = rails.at(share);
        const Vector3& road = sampleAt(track, s + (2.0 * share - 1.0) * halfStretch()).position;
        for (const double height : {kLookHeight, kRoofHeight}) {
            const Vector3 way = Vector3{road.x, road.y + height, road.z} - from;
            const double far = length(way);
            clear += sight.blocked(from, way / far, far - kAroundCar) ? 0.0 : 1.0;
            done++;
            if ((clear + total - done) / total < needed)
                return clear / total;
        }
    }
    return clear / total;
}

int TracksideStations::clearViews(const Track& track, const SightLines& sight) {
    int changed = 0;
    for (Station& station : stations_) {
        double best = clearShare(track, sight, station.rails, station.s, 0.0);
        if (best >= 1.0)
            continue;
        bool moved = false;
        Rails rails;
        for (const Place& place : kElsewhere) {
            const Rails there = railsAt(track, station.s, station.side * place.side, place.offset,
                                        station.height + place.higher);
            const double share = clearShare(track, sight, there, station.s, best + 1e-9);
            if (share <= best)
                continue;
            best = share;
            rails = there;
            moved = true;
            if (share >= 1.0)
                break;
        }
        if (best < kLeastClear && std::ranges::count(stations_, true, &Station::films) > 1)
            station.films = false;
        else if (moved)
            station.rails = rails;
        else
            continue;
        changed++;
    }
    return changed;
}

/// How far the car is past the middle of its stretch, the shorter way round
double TracksideCameras::from(std::size_t station, double s) const {
    const double lap = stations_.lap();
    const double past = wrapped(s - stations_.all()[station].s, lap);
    return past > lap * 0.5 ? past - lap : past;
}

TracksideCameras::View TracksideCameras::update(double seconds, const CarPose& car, double s, bool onKerb) {
    const double h = seconds > 0.0 ? js::min(seconds, kLongestStep) : 0.0;
    if (onAir_ && jumped(car_, car, seconds))
        onAir_ = false;
    car_ = car.position;

    std::size_t nearest = 0;
    double near = std::numeric_limits<double>::infinity();
    for (std::size_t k = 0; k < stations_.all().size(); k++)
        if (const double away = std::abs(from(k, s)); stations_.all()[k].films && away < near) {
            near = away;
            nearest = k;
        }
    now_.cut = !onAir_ || (nearest != now_.station && std::abs(from(now_.station, s)) > near + kNearer);
    if (now_.cut)
        now_.station = nearest;
    onAir_ = true;

    const double half = stations_.halfStretch();
    const double share = std::clamp((from(now_.station, s) + half) / (2.0 * half), 0.0, 1.0);
    now_.position = stations_.all()[now_.station].rails.at(share);

    Vector3 wanted = car.velocity * kLookAhead + car.position;
    wanted.y += kLookHeight;
    if (now_.cut) {
        now_.lookAt = wanted;
        lookVelocity_ = {};
    } else if (seconds > 0.0) {
        // Over all of the frame's time, however long
        const auto axis = [&](double Vector3::* part) {
            now_.lookAt.*part = follow(now_.lookAt.*part, lookVelocity_.*part, wanted_.*part, wanted.*part,
                                       kLookEase, seconds);
        };
        axis(&Vector3::x);
        axis(&Vector3::y);
        axis(&Vector3::z);
    }
    wanted_ = wanted;

    // The car about as large in every picture, and larger over a kerb
    const double far = distance(now_.position, car.position);
    const double fits = std::clamp(2.0 * js::atan(kHalfPicture / js::max(far, 1.0)) * kDegrees,
                                   kNarrowest + kKerbNarrower, kWidest);
    const double kerb = onKerb ? 1.0 : 0.0;
    if (now_.cut) {
        fieldOfView_ = fits;
        kerb_ = kerb;
    } else {
        fieldOfView_ += (fits - fieldOfView_) * (1.0 - js::exp(-h / kZoomEase));
        kerb_ += (kerb - kerb_) * (1.0 - js::exp(-h / (kerb > kerb_ ? kKerbIn : kKerbOut)));
    }
    now_.fieldOfViewDeg = std::clamp(fieldOfView_ - kKerbNarrower * kerb_, kNarrowest, kWidest);
    return now_;
}

} // namespace lcd
