#include "net/steward/road_yellow.hpp"

#include "core/jsmath.hpp"
#include "sim/lap_ring.hpp"

#include <algorithm>
#include <cmath>

namespace lcd::net {

namespace {

using Ahead = RaceCall::Ahead;

/// Apart from all others'
constexpr std::uint64_t kFirstId = 3'000'000;

Ahead troubleOf(const RoadYellow::Car& car) {
    // m/s
    constexpr double kStopped = 2.0;
    constexpr double kSlow = 9.0;
    constexpr double kSlowShare = 0.55;
    constexpr double kWrongWay = 3.0;
    constexpr double kRaces = 25.0;
    // Past the road's edge: off it, and in nobody's way (m)
    constexpr double kOff = 1.0;
    constexpr double kFar = 8.0;
    if (!car.racing)
        return Ahead::None;
    const double beyond = std::abs(car.lateral) - car.halfWidth;
    if (beyond > kFar)
        return Ahead::None;
    if (car.along < -kWrongWay)
        return Ahead::WrongWay;
    if (car.speed < kStopped)
        return Ahead::Stopped;
    if (car.speed < (car.own && *car.own > 0.0 ? js::min(kSlow, kSlowShare * *car.own) : kSlow))
        return Ahead::Slow;
    if (beyond > kOff)
        return Ahead::OffTrack;
    return car.hazard && car.speed < kRaces ? Ahead::Hazard : Ahead::None;
}

} // namespace

void RoadYellow::say(double now, RaceCall call) {
    constexpr std::size_t kMost = 20;
    call.id = kFirstId + ++count_;
    call.at = now;
    said_.push_back(std::move(call));
    if (said_.size() > kMost)
        said_.erase(said_.begin());
}

void RoadYellow::update(double seconds, const Moment& moment, std::span<const Car> cars) {
    // The flag is out from so far before the car to so far past it (m)
    constexpr double kBefore = 300.0;
    constexpr double kPast = 40.0;
    // Trouble has to last, and to be over, for so long (s)
    constexpr double kOn = 0.5;
    constexpr double kOffAfter = 1.0;
    constexpr double kHold = 1.0;
    // Everybody is slow at the start (s, m)
    constexpr double kQuiet = 10.0;
    constexpr double kGrace = 30.0;
    constexpr double kOffTheGrid = 150.0;
    const bool quiet = !moment.racing || moment.now < kQuiet;
    for (auto& [peer, watched] : cars_)
        watched.seen = false;
    std::optional<std::pair<double, Ahead>> nearest;
    for (const Car& car : cars) {
        Watched& it = cars_[car.peer];
        it.seen = true;
        // A poor connection puts it somewhere else
        const bool leapt = it.s && std::abs(wrapHalf(car.s - *it.s, moment.lap)) >
                                       js::max(40.0, std::abs(car.speed) * seconds * 4.0 + 25.0);
        it.s = car.s;
        const bool starting = car.distance - moment.first < kOffTheGrid && moment.now < kGrace;
        const Ahead why = quiet || starting || leapt ? Ahead::None : troubleOf(car);
        if (why != Ahead::None) {
            it.trouble += seconds;
            it.clear = 0.0;
            it.why = why;
            it.on = it.on || it.trouble >= kOn;
        } else {
            it.clear += seconds;
            it.trouble = 0.0;
            if (it.clear >= kOffAfter || !car.racing)
                it.on = false;
        }
        if (!it.on || quiet)
            continue;
        const double ahead = wrapHalf(car.s - moment.s, moment.lap);
        if (ahead <= kBefore && ahead >= -kPast && (!nearest || std::abs(ahead) < std::abs(nearest->first)))
            nearest = {ahead, it.why};
    }
    std::erase_if(cars_, [](const auto& it) { return !it.second.seen; });

    if (quiet) {
        shown_ = false;
        held_ = 0.0;
    } else if (nearest) {
        held_ = 0.0;
        if (!std::exchange(shown_, true))
            say(moment.now,
                {.kind = RaceCall::Kind::Flag, .flag = RaceCall::Flag::Yellow, .ahead = nearest->second});
    } else if (shown_) {
        held_ += seconds;
        if (held_ >= kHold) {
            shown_ = false;
            say(moment.now, {.kind = RaceCall::Kind::Green});
        }
    }
}

std::vector<RaceCall> RoadYellow::told(double now) const {
    constexpr double kTold = 6.0;
    constexpr double kClose = 1e-6;
    std::vector<RaceCall> out;
    for (auto it = said_.rbegin(); it != said_.rend(); ++it)
        if (now - it->at < kTold && it->at <= now + kClose)
            out.push_back(*it);
    return out;
}

} // namespace lcd::net
