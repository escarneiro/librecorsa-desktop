#pragma once

#include "sim/computer_drivers.hpp"
#include "sim/dice.hpp"
#include "sim/race_order.hpp"
#include "sim/race_setup.hpp"
#include "sim/race_timing.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lcd {

/// A race as its screens show it
struct RaceState {
    enum class Phase {
        /// Everybody stands on the grid
        Lights,
        Racing,
        /// For the player: the others may still be out
        Finished
    };
    Phase phase = Phase::Lights;
    /// Red ones, of five
    int lights = 0;
    /// Seconds since the start
    double now = 0.0;

    struct Standing {
        /// Its place in the field: the computer's drivers in their order, then the player
        std::size_t car = 0;
        bool player = false;
        int lap = 1;
        /// Seconds behind the leader, and behind the one before it
        double gap = 0.0;
        std::optional<double> interval{};
        bool finished = false;
        bool out = false;
        bool disqualified = false;
        std::optional<OutReason> why{};
        /// Whole milliseconds
        std::optional<double> best{};
        std::optional<double> last{};
        double penalty = 0.0;
        /// Along the lap (m)
        double s = 0.0;
        bool inPits = false;
        CompoundSlot tyres = CompoundSlot::Soft;
    };
    /// The leader first
    std::vector<Standing> order;
    /// The player's among them, 1 for the leader; of nobody's, 0
    std::size_t position = 0;
    /// The player's, or the leader's without one
    int lap = 1;
    /// None in a race over a time that isn't up yet
    std::optional<int> laps{};
    /// Of a race over a time (s)
    std::optional<double> timeLeft{};
    Splits splits;
    /// Once the player has finished, or is out
    std::vector<RaceResult> results;
    /// They don't change any more
    bool closed = false;
};

/// Against the computer's drivers: puts them all on the grid, starts them, counts their laps and says who is
/// where (the race of the web's `AiOpponentField`).
///
/// For later: rolling starts and those by the player's own clutch (8.11), penalties (8.13), flags (8.14),
/// fuel (8.15), the others' stops (8.16), qualifying (8.17).
class Race {
public:
    /// @param field its drivers have their cars, but haven't started. Has to live as long
    Race(DriverField& field, const Track& track) : field_(field), track_(track) {}

    /// Everybody goes to the grid
    /// @param seed the same one makes the same grid and the same race
    /// @param player nullptr without one. Has to live until the next start
    void start(const RaceSetup& setup, std::uint32_t seed, Weather* weather = nullptr,
               DrivenCar* player = nullptr);
    /// The player's car stands still in its next step
    bool holdsPlayer() const { return phase_ == RaceState::Phase::Lights; }
    /// One step for all but the player, whose car has made its own
    void drive(double seconds, Weather* weather = nullptr);
    /// The player's car can't go on
    void playerOut(OutReason why);

    RaceState::Phase phase() const { return phase_; }
    /// Red ones, of five
    int lights() const;
    bool playerIsOut() const { return playerOut_.has_value(); }
    /// Seconds since the lights went out
    double now() const { return now_; }
    /// Each car's place at the start, 0 for the front, as in `RaceState`
    const std::vector<std::size_t>& grid() const { return grid_; }
    /// The gaps' changes are since the last calls: a few times a second is enough
    RaceState state();

private:
    void lineUp(std::uint32_t seed);
    /// How many laps there are as far as anybody knows now
    double lapsToRun(double now);
    std::vector<Racer> racers() const;
    Racer racer(std::size_t car) const;
    /// As much of a race as anybody drives
    int mostLaps() const;

    DriverField& field_;
    const Track& track_;
    RaceSetup setup_;
    DrivenCar* player_ = nullptr;
    std::optional<std::uint32_t> seed_;
    /// For the lights
    Dice dice_;
    RaceState::Phase phase_ = RaceState::Phase::Lights;
    double lightsFor_ = 0.0;
    /// All five are lit for so long (s)
    double hold_ = 0.0;
    double now_ = 0.0;
    std::optional<OutReason> playerOut_;
    /// Of a race over a time, once that is up
    std::optional<int> lastLap_;
    std::vector<std::size_t> grid_;
    GapTimer gaps_{10.0};
    SplitTimer splits_;
    PlayerSplits playerSplits_;
};

/// What the drivers are called in a race: by their own codes, but for one who has the player's
std::vector<std::string> raceCodes(std::size_t drivers, std::string_view player);

} // namespace lcd
