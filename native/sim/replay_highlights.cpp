#include "sim/replay_highlights.hpp"

#include "core/jsmath.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace lcd {

namespace {

using Kind = ReplayHighlight::Kind;

constexpr double kNone = std::numeric_limits<double>::quiet_NaN();

// Of a highlight's play, before and after its moment (s)
constexpr double kBefore = 4.0;
constexpr double kAfter = 3.0;
/// With less of it left the last one already showed it (s)
constexpr double kShortest = 1.0;

/// Closer together they are one (s)
constexpr double kOne = 4.0;
/// Between the moments looked at (s)
constexpr double kStep = 0.25;
/// A pass counts once the new order has held for so long (s): side by side through a corner is none yet
constexpr double kHolds = 2.0;
/// Farther apart they don't race each other: a stop, or a crash (m)
constexpr double kRacing = 40.0;
constexpr double kOffTrack = 0.5;
/// Of a slide: the sine of the angle between where the car points and where it goes, its speed (m/s), and for
/// how long
constexpr double kSlideSine = 0.25;
constexpr double kSlideSpeed = 15.0;
constexpr double kSlides = 0.4;
/// Harder than this counts no more (m/s)
constexpr double kHardest = 15.0;
constexpr double kPlayersOwn = 3.0;

bool isPlayers(const ReplayHighlight& h) {
    return h.car == ReplayCar::kPlayer || h.other == ReplayCar::kPlayer;
}

void takeMoments(const Replay& replay, std::vector<ReplayHighlight>& out) {
    const ReplayMoment* fastest = nullptr;
    for (const ReplayMoment& m : replay.moments()) {
        switch (m.kind) {
        case ReplayMoment::Kind::Contact: {
            const bool turned = m.other == ReplayCar::kPlayer;
            out.push_back({.time = m.time,
                           .kind = Kind::Contact,
                           .car = turned ? ReplayCar::kPlayer : m.car,
                           .other = turned ? m.car : m.other,
                           .score = 5.0 + js::min(m.value, kHardest) / 3.0});
            break;
        }
        case ReplayMoment::Kind::Wall:
            out.push_back({.time = m.time,
                           .kind = Kind::Wall,
                           .car = m.car,
                           .score = 4.0 + js::min(m.value, kHardest) / 3.0});
            break;
        case ReplayMoment::Kind::Best:
            if (m.value > 0.0 && (fastest == nullptr || m.value < fastest->value))
                fastest = &m;
            break;
        }
    }
    if (fastest != nullptr)
        out.push_back({.time = fastest->time, .kind = Kind::FastestLap, .car = fastest->car, .score = 7.0});
}

/// Where a car was, and when
struct GroundPlace {
    double time;
    double x;
    double z;
};

/// One car as the recording is gone through
struct Watched {
    int id = 0;
    // NaN while it isn't
    double offSince = kNone;
    double slidesSince = kNone;
    double worst = 0.0;
    /// Where it was at the last moment looked at
    std::optional<GroundPlace> last{};
    double distance = kNone;
    bool pit = false;

    void look(double time, const std::optional<ReplayCar>& car, std::vector<ReplayHighlight>& out);

private:
    double sideways(double time, const ReplayCar& car) const;
};

double Watched::sideways(double time, const ReplayCar& car) const {
    const double seconds = time - last->time;
    const double x = (car.position.x - last->x) / seconds;
    const double z = (car.position.z - last->z) / seconds;
    const double speed = js::hypot(x, z);
    if (!(speed >= kSlideSpeed))
        return 0.0;
    const Quaternion& q = car.orientation;
    const double aheadX = 2.0 * (q.x * q.z + q.w * q.y);
    const double aheadZ = 1.0 - 2.0 * (q.x * q.x + q.y * q.y);
    const double size = js::hypot(aheadX, aheadZ);
    return size > 1e-6 ? std::abs(x * aheadZ - z * aheadX) / (speed * size) : 0.0;
}

void Watched::look(double time, const std::optional<ReplayCar>& car, std::vector<ReplayHighlight>& out) {
    if (!car) {
        distance = offSince = slidesSince = kNone;
        last.reset();
        return;
    }
    distance = car->distance.value_or(kNone);
    pit = car->pit;
    if (car->offTrack && !pit) {
        if (std::isnan(offSince))
            offSince = time;
    } else {
        if (time - offSince >= kOffTrack)
            out.push_back({.time = offSince,
                           .kind = Kind::OffTrack,
                           .car = id,
                           .score = 3.0 + js::min(time - offSince, 6.0) / 2.0});
        offSince = kNone;
    }
    if (last && time > last->time && time - last->time < 1.0) {
        const double slides = sideways(time, *car);
        if (slides >= kSlideSine && !pit) {
            if (std::isnan(slidesSince)) {
                slidesSince = time;
                worst = 0.0;
            }
            worst = js::max(worst, slides);
        } else {
            if (time - slidesSince >= kSlides)
                out.push_back(
                    {.time = slidesSince, .kind = Kind::Slide, .car = id, .score = 2.0 + worst * 4.0});
            slidesSince = kNone;
        }
    }
    last = GroundPlace{time, car->position.x, car->position.z};
}

/// Two cars, one of which may pass the other
struct Pair {
    /// Which is ahead: 1 the first, -1 the second, 0 while it isn't known
    int order = 0;
    /// A new order that has yet to hold, and since when
    int coming = 0;
    double since = 0.0;

    void look(double time, const Watched& a, const Watched& b, std::vector<ReplayHighlight>& out) {
        if (std::isnan(a.distance) || std::isnan(b.distance) || a.pit || b.pit) {
            order = coming = 0;
            return;
        }
        const int now = a.distance > b.distance ? 1 : a.distance < b.distance ? -1 : 0;
        if (now == 0)
            return;
        if (order == 0) {
            order = now;
        } else if (now == order) {
            coming = 0;
        } else if (std::abs(a.distance - b.distance) > kRacing) {
            order = now;
            coming = 0;
        } else if (coming != now) {
            coming = now;
            since = time;
        } else if (time - since >= kHolds) {
            out.push_back({.time = since,
                           .kind = Kind::Overtake,
                           .car = now > 0 ? a.id : b.id,
                           .other = now > 0 ? b.id : a.id,
                           .score = 6.0});
            order = now;
            coming = 0;
        }
    }
};

void watch(const Replay& replay, std::vector<ReplayHighlight>& out) {
    std::vector<Watched> cars;
    for (const int id : replay.cars())
        cars.emplace_back().id = id;
    std::vector<Pair> pairs(cars.size() * cars.size());
    std::optional<std::size_t> before;
    for (double t = replay.start(); t <= replay.end() + 1e-6; t += kStep) {
        const std::size_t i = replay.indexAt(t);
        if (before == i)
            continue;
        before = i;
        const double time = replay.timeAt(i);
        for (Watched& car : cars)
            car.look(time, replay.recorded(i, car.id), out);
        for (std::size_t a = 0; a < cars.size(); a++)
            for (std::size_t b = a + 1; b < cars.size(); b++)
                pairs[a * cars.size() + b].look(time, cars[a], cars[b], out);
    }
}

} // namespace

std::vector<ReplayHighlight> findHighlights(const Replay& replay, std::size_t most) {
    if (replay.size() < 2 || most == 0)
        return {};
    std::vector<ReplayHighlight> found;
    takeMoments(replay, found);
    watch(replay, found);
    for (ReplayHighlight& h : found)
        if (isPlayers(h))
            h.score += kPlayersOwn;

    // The best of those close together
    std::ranges::stable_sort(found, {}, &ReplayHighlight::time);
    std::vector<ReplayHighlight> out;
    double first = -std::numeric_limits<double>::infinity();
    for (const ReplayHighlight& h : found) {
        if (!out.empty() && h.time - first <= kOne) {
            if (h.score > out.back().score)
                out.back() = h;
            continue;
        }
        out.push_back(h);
        first = h.time;
    }
    if (out.size() <= most)
        return out;
    std::ranges::stable_sort(out, [](const ReplayHighlight& a, const ReplayHighlight& b) {
        if (a.score != b.score)
            return a.score > b.score;
        return isPlayers(a) != isPlayers(b) ? isPlayers(a) : a.time < b.time;
    });
    out.resize(most);
    std::ranges::stable_sort(out, {}, &ReplayHighlight::time);
    return out;
}

HighlightReel::HighlightReel(std::span<const ReplayHighlight> highlights, double start, double end) {
    double last = -std::numeric_limits<double>::infinity();
    for (const ReplayHighlight& h : highlights) {
        const double from = js::max(js::max(start, h.time - kBefore), last);
        const double to = js::min(end, h.time + kAfter);
        windows_.push_back({.from = from, .to = js::max(from, to)});
        last = js::max(last, to);
    }
}

bool HighlightReel::go(std::size_t from) {
    for (std::size_t i = from; i < windows_.size(); i++)
        if (windows_[i].to - windows_[i].from >= kShortest) {
            index_ = i;
            return true;
        }
    return false;
}

} // namespace lcd
