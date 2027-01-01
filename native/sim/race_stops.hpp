#pragma once

#include "sim/car_data.hpp"
#include "sim/pit_lane.hpp"
#include "sim/tyre_calls.hpp"

#include <vector>

/// What a race asks of everybody's stops (the web's `race-rules.ts` and `ai-opponents.ts`)
namespace lcd {

/// The tyres that a car has run on in a race
class CompoundsUsed {
public:
    void start(CompoundSlot first) { used_ = {first}; }
    void add(CompoundSlot compound);
    bool has(CompoundSlot compound) const;
    /// Two different ones for a dry road, or any for rain
    bool satisfied() const;

private:
    std::vector<CompoundSlot> used_;
};

/// Of a race on a circuit with a pit lane
struct RaceStops {
    /// Has to live as long
    const PitLane* lane = nullptr;
    int required = 0;
    /// And where any is, every car runs on two different compounds, unless it rains
    bool twoCompounds = false;
    /// Of the race: as far as anybody knows now, and as it looked at the start
    int laps = 0;
    int expected = 0;

    /// What the drivers make of the weather, and when they next look (s, of the race)
    TyreCalls calls{};
    double nextLook = 0.0;
    /// When each driver throws the dice for its stops: before all else, or last (in a room)
    bool plannedLast = false;

    bool asksTwoCompounds() const { return twoCompounds && required >= 1; }
};

/// For each stop that was asked for and not made, and for only one compound (s)
inline constexpr double kMissedStop = 30.0;
inline constexpr double kMissedCompound = 30.0;

/// How many stops a race can ask for: not in its first or last lap, and one in ten minutes
/// @param minutes 0 for a race over laps
int possibleStops(int wanted, int laps, int minutes);

/// The laps of a race over a time, as a guess
/// @param lap how long one takes (s)
int lapsIn(int minutes, double lap);

} // namespace lcd
