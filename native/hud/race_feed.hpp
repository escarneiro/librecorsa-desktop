#pragma once

#include "sim/race.hpp"

#include <map>
#include <optional>
#include <utility>
#include <vector>

/// What the HUD says about a race while it runs (the web's `lib/broadcast`): cards for what happens
/// to a driver, the battle beside the player and the last lap. All from its
/// `RaceState`, read in order; times are the caller's clock, in ms.
namespace lcd::hud {

struct RaceEvent {
    enum class Kind { PitStop, FastestLap, NewLeader, Retired, Winner };
    /// The later in the list, the sooner it is shown
    Kind kind = Kind::PitStop;
    /// As `RaceState::Standing::car`
    std::size_t car = 0;
    bool player = false;
    /// Of a new leader
    int lap = 0;
    /// Of a fastest lap (ms)
    double lapMs = 0.0;
    /// Standing in the box (s), where it was seen, and what was fitted
    std::optional<double> stationary{};
    CompoundSlot tyres = CompoundSlot::Soft;

    bool operator==(const RaceEvent&) const = default;
};

/// What has happened since the last state it was shown. Nothing in the first one, at the lights, or where the
/// race went back in time
class RaceEventDetector {
public:
    std::vector<RaceEvent> update(const RaceState& race, double nowMs);
    void reset() { *this = {}; }

private:
    struct Seen {
        bool out = false;
        int stops = 0;
        std::optional<double> box{};
    };
    std::map<std::size_t, Seen> cars_;
    bool primed_ = false;
    std::optional<std::size_t> leader_;
    /// Who may be the new one, and since when
    std::optional<std::pair<std::size_t, double>> candidate_;
    std::optional<double> best_;
    bool won_ = false;
    std::optional<double> furthest_;
};

/// One card at a time, the most important first
class RaceCards {
public:
    static constexpr double kShown = 5000.0;

    struct Card {
        RaceEvent event;
        /// Another for each card
        int id = 0;
        double since = 0.0;
    };

    void push(const std::vector<RaceEvent>& events, double nowMs);
    /// @param hold no new one may come: race control is speaking
    const std::optional<Card>& current(double nowMs, bool hold = false);
    void clear();
    std::size_t waiting() const { return waiting_.size(); }

private:
    std::vector<std::pair<RaceEvent, double>> waiting_;
    std::optional<Card> card_;
    double freeAt_ = 0.0;
    int count_ = 0;
};

/// What becomes of the gap between two cars
struct BattleForecast {
    enum class Kind { Attacking, Closing, PullingAway, Stable };
    Kind kind = Kind::Stable;
    /// Seconds a lap
    double rate = 0.0;
    /// Until the one ahead is reached, where that is within the race
    std::optional<int> laps{};

    bool operator==(const BattleForecast&) const = default;
};
/// @param gaps at the last lap lines, the oldest first
/// @param lapsLeft for the car behind, the one it is on counted. None where nobody knows
std::optional<BattleForecast> battleForecast(const std::vector<double>& gaps, double gapNow, int lapsLeft);

/// Two cars after each other
struct Battle {
    /// That of the one ahead
    int position = 0;
    /// As `RaceState::Standing::car`
    std::size_t ahead = 0;
    std::size_t behind = 0;
    double gap = 0.0;
    std::optional<BattleForecast> forecast{};
    /// Another for each battle
    int id = 0;

    bool operator==(const Battle&) const = default;
};

/// The battle to show, for a while and then none for a while
class BattleTracker {
public:
    /// @param own only the player's: else the closest of the first ten stands in
    std::optional<Battle> update(const RaceState& race, double nowMs, bool own);
    void reset() { *this = {}; }

private:
    struct History {
        std::size_t ahead = 0;
        int lap = 0;
        std::vector<double> gaps;
    };
    using Pair = std::pair<std::size_t, std::size_t>;
    struct Shown {
        Pair pair;
        double since = 0.0;
    };
    Battle view(const RaceState& race, std::size_t ahead) const;

    std::map<std::size_t, History> history_;
    std::map<Pair, double> closeSince_;
    std::optional<Shown> shown_;
    std::optional<Pair> last_;
    double offUntil_ = 0.0;
    int count_ = 0;
};

/// The player is in the race and still drives in it
bool playerDrives(const RaceState& race);

/// Whether the race is on its last lap, and the player on their own last one: the lap that ends at the flag
struct FinalLap {
    bool race = false;
    bool player = false;

    bool operator==(const FinalLap&) const = default;
};
FinalLap finalLap(const RaceState& race);

/// Says so for a while as the leader starts it
class FinalLapCue {
public:
    static constexpr double kShown = 6000.0;
    /// @param race nullptr without one
    bool update(const RaceState* race, double nowMs);

private:
    bool armed_ = false;
    std::optional<double> since_;
};

/// The rest of this lap counted; none without a number of laps
std::optional<double> raceLapsToGo(const RaceState* race, double progress);

} // namespace lcd::hud
