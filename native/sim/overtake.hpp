#pragma once

#include "sim/flaps.hpp"

#include <functional>

/// The overtake mode of 2026 (the web's `OvertakeGrant`): in a race it is earned right behind another car at
/// one place of the lap, and from a second place on it may be used until the car comes there again. Outside
/// of a race it is always on.
namespace lcd {

/// What race control says to one car
struct RaceAids {
    /// A race is on, and the car is in it
    bool racing = false;
    /// Close enough behind another car, asked at the place where it counts
    std::function<bool()> earns = nullptr;
    /// Not now: a yellow flag, the safety car, or the formation before a rolling start
    bool shut = false;
};

class OvertakeMode {
public:
    /// The car has gone from one share of the lap to another
    /// @param earnedAt, usedFrom shares of the lap
    void pass(double from, double to, double earnedAt, double usedFrom, const RaceAids& aids) {
        if (passed(from, to, earnedAt))
            earned_ = aids.racing && aids.earns && aids.earns();
        if (passed(from, to, usedFrom)) {
            active_ = earned_;
            laps_++;
        }
    }
    void reset() { earned_ = active_ = false; }

    bool isEarned() const { return earned_; }
    bool mayBeUsed(const RaceAids& aids) const { return !aids.racing || (active_ && !aids.shut); }
    /// The battery may take more in this lap
    bool chargesMore(const RaceAids& aids) const { return aids.racing && active_ && !aids.shut; }
    /// One more each time it may begin
    int laps() const { return laps_; }

private:
    bool earned_ = false;
    bool active_ = false;
    int laps_ = 0;
};

} // namespace lcd
