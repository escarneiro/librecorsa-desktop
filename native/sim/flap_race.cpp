#include "sim/flap_race.hpp"

#include "core/jsmath.hpp"

#include <cmath>
#include <limits>

namespace lcd {

bool earnsFlaps(std::optional<double> gap, int leaderLaps) {
    // Laps of the leader before anybody may, and the gap that earns it (s)
    constexpr int kFirstLaps = 2;
    constexpr double kGap = 1.0;
    return leaderLaps >= kFirstLaps && gap && *gap <= kGap;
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
