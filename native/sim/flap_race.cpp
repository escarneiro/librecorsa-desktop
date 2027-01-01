#include "sim/flap_race.hpp"

#include "core/jsmath.hpp"

#include <cmath>
#include <limits>

namespace lcd {

bool isNearEnough(std::optional<double> gap) {
    /// s
    constexpr double kGap = 1.0;
    return gap && *gap <= kGap;
}

bool earnsFlaps(std::optional<double> gap, int leaderLaps) {
    /// Of the leader, before anybody may
    constexpr int kFirstLaps = 2;
    return leaderLaps >= kFirstLaps && isNearEnough(gap);
}

std::optional<CarAhead> carAheadOnRoad(double distance, std::span<const CarOnRoad> others, double lapLength) {
    double best = std::numeric_limits<double>::infinity();
    const CarOnRoad* ahead = nullptr;
    for (const CarOnRoad& other : others) {
        const double apart =
            std::fmod(std::fmod(other.distance - distance, lapLength) + lapLength, lapLength);
        if (apart > 0.0 && apart < best) {
            best = apart;
            ahead = &other;
        }
    }
    if (ahead == nullptr)
        return std::nullopt;
    const double lapsDown = js::round((distance + best - ahead->distance) / lapLength);
    return CarAhead{.car = ahead->car, .apart = best, .passedHere = distance - lapsDown * lapLength};
}

std::optional<WetLockout::Call> WetLockout::update(bool dry, int leaderLaps) {
    if (!dry) {
        const bool before = wet_;
        wet_ = true;
        freeAt_.reset();
        return before ? std::nullopt : std::optional(Call::Shut);
    }
    if (wet_) {
        wet_ = false;
        freeAt_ = leaderLaps + kLaps;
        return Call::Soon;
    }
    if (freeAt_ && leaderLaps >= *freeAt_) {
        freeAt_.reset();
        return Call::Free;
    }
    return std::nullopt;
}

} // namespace lcd
