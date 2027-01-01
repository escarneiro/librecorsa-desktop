#pragma once

#include <cstddef>
#include <optional>
#include <span>

/// When a race lets a car open its flaps (the web's `overtaking-rules.ts`, as it was up to 2025)
namespace lcd {

/// Race control's word at a detection point
/// @param gap to the car ahead on the road (s), if there is one
/// @param leaderLaps that the first car has completed
bool earnsFlaps(std::optional<double> gap, int leaderLaps);

/// The same for the overtake mode of 2026, which asks for no laps first
bool isNearEnough(std::optional<double> gap);

/// A car of the race, by its distance since the start (m)
struct CarOnRoad {
    std::size_t car = 0;
    double distance = 0.0;
};
struct CarAhead {
    std::size_t car = 0;
    /// As far ahead (m)
    double apart = 0.0;
    /// Its own distance when it was where the car behind is now
    double passedHere = 0.0;
};
/// The next one on the road, be it laps behind or ahead
std::optional<CarAhead> carAheadOnRoad(double distance, std::span<const CarOnRoad> others, double lapLength);

/// A wet road shuts the flaps, and they stay shut until the leader has driven some laps on the dry one
class WetLockout {
public:
    enum class Call { Shut, Soon, Free };
    /// Laps that the leader drives before they are free again
    static constexpr int kLaps = 2;
    std::optional<Call> update(bool dry, int leaderLaps);
    bool isShut() const { return wet_ || freeAt_; }

private:
    bool wet_ = false;
    std::optional<int> freeAt_;
};

} // namespace lcd
