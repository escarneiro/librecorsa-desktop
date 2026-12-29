#pragma once

#include "sim/replay.hpp"

#include <optional>
#include <span>

namespace lcd {

/// What a replay says of the car that it follows (the web's `replay-view.ts`)
struct ReplayView {
    double speedKmh = 0.0;
    int gear = 0;
    double rpm = 0.0;
    // 0 to 1
    double throttle = 0.0;
    double brake = 0.0;
    /// Share of the lock, + to the right
    double steering = 0.0;
    /// In the race, 1 for the first; none outside one
    std::optional<int> position{};
    /// How many have a place in it
    int of = 0;
    bool pit = false;
    bool offTrack = false;

    bool operator==(const ReplayView&) const = default;
};

/// @param cars all of them, at one moment
/// @returns none for a car that isn't among them
std::optional<ReplayView> replayView(std::span<const ReplayCar> cars, int car);

} // namespace lcd
