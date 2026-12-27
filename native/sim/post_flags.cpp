#include "sim/post_flags.hpp"

#include "core/jsmath.hpp"
#include "sim/lap_ring.hpp"

#include <algorithm>
#include <cmath>
#include <optional>

namespace lcd {

namespace {

enum class Danger { None, Slow, Grave };

/// @param along its speed along the road (m/s)
Danger dangerOf(const PostFlags::Car& car, double speed, double along, double pastEdge) {
    // Farther from the road it is in nobody's way (m)
    constexpr double kNear = 8.0;
    constexpr double kOff = 1.0;
    // m/s
    constexpr double kWrongWay = 3.0;
    constexpr double kStands = 2.0;
    constexpr double kSlow = 9.0;
    if (!car.racing || pastEdge > kNear)
        return Danger::None;
    if (along < -kWrongWay || speed < kStands)
        return Danger::Grave;
    return speed < kSlow || pastEdge > kOff ? Danger::Slow : Danger::None;
}

} // namespace

bool PostFlags::between(double now) {
    constexpr double kFlashes = 1.6;
    return std::fmod(std::floor(now * kFlashes * 2.0), 2.0) == 1.0;
}

void PostFlags::update(double seconds, double now, const Race& race, const Track& track) {
    constexpr double kEvery = 0.2;
    waited_ += seconds;
    if (waited_ < kEvery)
        return;
    judge(waited_, now, race, track);
    waited_ = 0.0;
}

void PostFlags::judge(double seconds, double now, const Race& race, const Track& track) {
    // Off the start everybody is slow; and so long there has to be trouble, or none (s)
    constexpr double kStart = 10.0;
    constexpr double kRises = 0.5;
    constexpr double kFalls = 1.0;
    // Before a car in trouble and past it (m)
    constexpr double kBefore = 300.0;
    constexpr double kPast = 40.0;
    constexpr double kGreen = 8.0;
    constexpr double kBlueWithin = 300.0;
    racingFor_ = race.racing ? racingFor_ + seconds : 0.0;
    const bool watched = race.racing && racingFor_ >= kStart;
    if (watched) {
        std::map<std::size_t, Trouble> after;
        for (const Car& car : race.cars) {
            const auto before = cars_.find(car.id);
            Trouble it = before != cars_.end() ? before->second : Trouble{};
            const Track::Projection at = track.project(car.place.x, car.place.z, car.s);
            const Vector3& way = at.sample.tangent;
            const double level = js::hypot(way.x, way.z);
            const double along =
                (car.velocity.x * way.x + car.velocity.z * way.z) / (level != 0.0 ? level : 1.0);
            const Danger danger = dangerOf(car, js::hypot(car.velocity.x, car.velocity.z), along,
                                           std::abs(at.lateral) - at.sample.width / 2.0);
            if (danger != Danger::None) {
                it.lasts += seconds;
                it.gone = 0.0;
                it.grave = danger == Danger::Grave;
                it.s = at.s;
                it.on = it.on || it.lasts >= kRises;
            } else {
                it.gone += seconds;
                it.lasts = 0.0;
                it.on = it.on && it.gone < kFalls && car.racing;
            }
            after.emplace(car.id, it);
        }
        cars_ = std::move(after);
    } else {
        cars_.clear();
    }

    std::optional<std::size_t> blue;
    if (watched && race.blue) {
        double nearest = kBlueWithin;
        for (std::size_t i = 0; i < posts_.size(); i++)
            if (const double ahead = wrapHalf(posts_[i] - race.s, track.length());
                ahead >= 0.0 && ahead < nearest) {
                nearest = ahead;
                blue = i;
            }
    }
    for (std::size_t i = 0; i < posts_.size(); i++) {
        PostFlag shows = PostFlag::None;
        if (race.racing && race.safetyCar)
            shows = PostFlag::DoubleYellow;
        else
            for (const auto& [id, it] : cars_)
                if (const double ahead = wrapHalf(it.s - posts_[i], track.length());
                    it.on && ahead <= kBefore && ahead >= -kPast)
                    shows = std::max(shows, it.grave ? PostFlag::DoubleYellow : PostFlag::Yellow);
        State& state = states_[i];
        const bool yellow = shows != PostFlag::None;
        if (!yellow && state.yellow && race.racing)
            state.greenUntil = now + kGreen;
        state.yellow = yellow;
        if (!yellow)
            shows = i == blue ? PostFlag::Blue : now < state.greenUntil ? PostFlag::Green : PostFlag::None;
        constexpr double kShownWithin = 600.0;
        if (always_ && std::abs(wrapHalf(posts_[i] - race.s, track.length())) < kShownWithin)
            shows = *always_;
        state.shows = shows;
    }
}

} // namespace lcd
