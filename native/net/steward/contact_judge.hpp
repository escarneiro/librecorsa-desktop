#pragma once

#include "net/steward/car_history.hpp"
#include "sim/race_incidents.hpp"

#include <optional>

/// Whose fault a contact between two cars was that each know only their own half of it, from what both said
/// of themselves. Every doubt makes it a racing incident (the web's `contact-judge.ts`)
namespace lcd::net {

struct ContactVerdict {
    /// Their own words put the two together
    bool confirmed = false;
    /// But too loosely to say who was where
    bool doubtful = false;
    /// The second of the two that were asked about is the one behind
    bool turned = false;
    /// 0 for the car behind, 1 for the other
    std::optional<int> guilty{};
    RaceFault why = RaceFault::None;
    /// Into a car that brakes, fast enough to matter
    bool punt = false;
    /// How fast they closed on each other (m/s)
    double closing = 0.0;
};

/// @param at on the host's clock (ms)
/// @param reported how fast they closed, by the word of the one or the other (m/s)
ContactVerdict judgeTouch(const CarHistory& one, const CarHistory& other, double at, double reported);

/// What became of a car in the seconds after a touch
struct Aftermath {
    bool spun = false;
    /// Knocked out of its way
    bool slowed = false;
    bool off = false;
};
/// A car that was spinning already was neither spun nor slowed by it
/// @param window (ms)
Aftermath aftermathOf(const CarHistory& car, double at, double window);

} // namespace lcd::net
