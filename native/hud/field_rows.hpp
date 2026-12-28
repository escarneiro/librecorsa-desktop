#pragma once

#include "hud/blade.hpp"
#include "hud/layout_parts.hpp"
#include "hud/tyre_card.hpp"
#include "sim/car_damage.hpp"
#include "sim/race.hpp"

#include <array>
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

/// What the web version's fuller HUD layouts read in their tables, worked out as they do: everybody in the
/// race and which of them a short table shows (`third-party-data.ts`, `RacingLineHud.tsx`,
/// `EnduranceHud.tsx`, `PitWallPages.tsx`), the sectors against the bests, the fuel to the flag, the tyres'
/// strips. UTF-8.
namespace lcd::hud {

/// One of the race's cars
struct FieldRow {
    std::size_t car = 0;
    int position = 0;
    bool player = false;
    bool out = false;
    bool disqualified = false;
    bool finished = false;
    /// s
    double penalty = 0.0;
    CompoundSlot tyres = CompoundSlot::Soft;
    bool inPits = false;
    int stops = 0;
    // Seconds as text, without a sign
    std::string toLeader;
    std::string interval;
    /// To the player, empty for its own and at the lights; and whether the car is ahead of it
    std::string gap;
    bool ahead = false;
    /// Next to the player in the order: 1 before it, -1 behind
    int side = 0;
    /// How that one's gap moved, once known, and whether to the player's good (1), not (-1), or it stays (0)
    std::string change;
    int trend = 0;
    /// Laps, "-:--.---" for none
    std::string last;
    std::string best;
    /// It has the race's fastest lap, and that was its last one
    bool fastest = false;
    bool fastestNow = false;

    bool operator==(const FieldRow&) const = default;
};
/// The leader first
std::vector<FieldRow> fieldRows(const RaceState& race);

/// Whom a table of so many lines shows of an order: all, or the leader and a run round the player, by their
/// places from 0 (`leaderboardWindow`)
std::vector<std::size_t> leadersAndPlayer(std::size_t count, std::size_t me, std::size_t rows);
/// Where so many lines start that have the player in the middle, held inside the order (`towerStart`)
std::size_t roundThePlayer(std::size_t count, std::size_t me, std::size_t rows);
/// So many cars near on the road, an odd number, the player as near the middle as they allow (`relativeRows`)
std::vector<RoadRow> roadWindow(const RaceState& race, double lapLength, std::optional<double> lap,
                                std::size_t rows);

/// The flag as the tables' heads have it
struct RaceFlag {
    enum class Kind { Grid, Green, Caution, Blue, LastLap, Finished, Out };
    Kind kind = Kind::Grid;
    std::string word;

    bool operator==(const RaceFlag&) const = default;
};
RaceFlag raceFlag(const RaceState& race);

/// A sector of the lap under way
struct SectorRead {
    enum class State { ToCome, Running, Done };
    State state = State::ToCome;
    /// "31.204"; "--.---" to come
    std::string time;
    /// To the best that it had when the lap began, "−0.112"; empty without one
    std::string delta;
    /// Once it is done: the best of all, the player's best, or slower
    std::optional<Tone> mark;

    bool operator==(const SectorRead&) const = default;
};
std::array<SectorRead, 3> sectorReads(const BladeInputs& t,
                                      const std::array<std::optional<double>, 3>& startBests);

/// The fuel to the flag
struct FuelSheet {
    /// kg
    double fuel = 0.0;
    std::optional<double> perLap;
    /// That it lasts
    std::optional<double> laps;
    /// To the flag, of a race over laps that the player still drives
    std::optional<double> toGo;
    /// Used since the start of the run (kg), and what is left of that load, 0 to 1
    double used = 0.0;
    double share = 0.0;
    /// It doesn't reach the flag, or for two laps outside a race
    bool low = false;

    /// Over at the flag, or short (laps, kg)
    std::optional<double> marginLaps() const;
    std::optional<double> marginKg() const;
    bool operator==(const FuelSheet&) const = default;
};
/// @param race nullptr outside one
/// @param progress of the lap, 0 to 1
FuelSheet fuelSheet(double fuel, std::optional<double> perLap, double startFuel, const RaceState* race,
                    double progress);

/// A tyre with its strips and its brake
struct TyreSheet {
    std::string temperature;
    /// How far it is over its window, or under it with a minus (°C); 0 inside
    double outside = 0.0;
    struct Strip {
        /// Whole, without a sign
        std::string temperature;
        Rgb heat;
        /// 0 cold, 1 right, 2 warm, 3 hot
        int level = 1;

        bool operator==(const Strip&) const = default;
    };
    /// Left to right as seen from behind
    std::array<Strip, 3> strips;
    std::string pressure;
    /// To the best one, and it is near enough
    std::string offset;
    bool offsetGood = false;
    std::string brake;
    Rgb glow;
    /// Tread left (%), whole
    double life = 0.0;
    bool flat = false;
    /// The worst that shows on its tread: "Grain", or empty
    std::string condition;

    bool operator==(const TyreSheet&) const = default;
};
std::array<TyreSheet, kWheels> tyreSheets(const std::array<TyreReading, kWheels>& tyres,
                                          const std::array<double, 2>& window,
                                          const std::array<bool, kWheels>& flat, TemperatureUnit temperature,
                                          PressureUnit pressure);

/// The worst thing that is wrong with the car: "Front · Minor", "Puncture", "No damage" (`damageLine`)
struct ConditionLine {
    std::string words;
    Tone tone = Tone::Slate;

    bool operator==(const ConditionLine&) const = default;
};
ConditionLine conditionLine(const std::optional<DamageReading>& damage);

} // namespace lcd::hud
