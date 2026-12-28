#pragma once

#include "hud/blade.hpp"
#include "hud/race_tables.hpp"
#include "hud/third_party.hpp"
#include "sim/race.hpp"
#include "sim/track_limits.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

/// What the web version's layouts after Retro UI, Rennsport HUD ("Blocks") and Grand Prix work out for
/// themselves (`RetroHud.tsx`, `BlocksHud.tsx`, `GrandPrixHud.tsx`). UTF-8.
namespace lcd::hud {

/// Retro's gap on the road, a car ahead having the minus: "−1.4", "+0.8", "0.0" of the player; or "PIT 2.4"
std::string retroGap(const ListRow& row);

/// Blocks' in the order: "Out", "Finished", "PIT 2.4", "Leader", "+2 Laps", "+1.234"
/// @param row from `orderRows` with the same `gaps`
/// @param leaderLap the leader's
std::string blocksGap(const ListRow& row, GapsTo gaps, int leaderLap);

/// A sector that Blocks fills once it is done: the best of all, the player's best or quicker than in the lap
/// before, slower than that, or slower than the best with no lap before
/// @param best, previous ms; @param alone in no race
Tone blocksSector(double ms, std::optional<double> best, std::optional<double> previous, bool alone);

/// How far its delta's bar goes to one side, 0 to 1: the first tenths fill most of it
double blocksDelta(std::optional<double> seconds);

/// The row under Blocks' sectors
struct BlocksFlag {
    enum class Kind {
        /// Out of the race, off the track, a lap deleted, too fast behind the safety car
        Wrong,
        Finished,
        Yellow,
        Blue,
        LastLap
    };
    Kind kind = Kind::Wrong;
    std::string text;

    bool operator==(const BlocksFlag&) const = default;
};
/// @param race nullptr without one
/// @param lapTime of the lap under way (ms)
/// @param code of a car in the field
std::optional<BlocksFlag> blocksFlag(const RaceState* race, const LimitsReading& limits, bool offTrack,
                                     bool lapInvalid, double lapTime,
                                     const std::function<std::string(std::size_t)>& code);

/// Grand Prix's six lines, as places in the order: the first six, or the first three and those round the
/// player
std::vector<std::size_t> grandPrixRows(std::size_t cars, std::optional<std::size_t> player);

/// Its tyres' letter and colour
struct GrandPrixTyres {
    char letter;
    std::uint32_t colour;
};
GrandPrixTyres grandPrixTyres(CompoundSlot slot);
// Its colours for a tyre's temperature (°C) and its wear (%)
std::uint32_t grandPrixHeat(double celsius);
std::uint32_t grandPrixWear(double percent);

/// Its gap: the leader's best lap, "+1.234", "PIT 2.4" or "OUT"
/// @param at a place in the order
std::string grandPrixGap(const RaceState& race, std::size_t at, GapsTo gaps);

} // namespace lcd::hud
