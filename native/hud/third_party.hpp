#pragma once

#include "hud/cars_about.hpp"
#include "hud/race_tables.hpp"
#include "sim/race.hpp"

#include <array>
#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <vector>

/// What the web version's layouts after other projects' HUDs work out for themselves: the rows of their
/// lists (`third-party-data.ts`, `TinyPedalWidgets.tsx`, `IrDashiesHud.tsx`, `RaceVisionHud.tsx`), the two
/// neighbours of Head to Head and its bars for a car alongside (`HeadToHeadHud.tsx`), and the pedals' trace
/// of the first and the third. UTF-8.
namespace lcd::hud {

/// A car in one of their lists
struct ListRow {
    std::size_t car = 0;
    bool player = false;
    int position = 0;
    /// s: in the order behind the leader, or the car before; on the road to the player, + ahead of it
    std::optional<double> gap{};
    /// Laps ahead of the player's
    double laps = 0.0;
    /// The one it is in
    int lap = 0;
    bool out = false;
    bool finished = false;
    bool inPits = false;
    /// In its box since (s)
    std::optional<double> inBox{};
    // ms
    std::optional<double> best{};
    std::optional<double> last{};
    /// The best lap of all is its best, or its last one; or the last one is its own best
    bool fastest = false;
    bool fastestNow = false;
    bool ownBest = false;

    bool operator==(const ListRow&) const = default;
};
/// The best lap of anybody (ms)
/// @param mine the player's, which the race may know a moment later
std::optional<double> bestOfAll(const RaceState* race, std::optional<double> mine);
/// The leader and those round the player
/// @param gaps to the leader, or else to the car before
std::vector<ListRow> orderRows(const RaceState& race, GapsTo gaps, double lapLength,
                               std::optional<double> fastest, std::size_t rows);
/// So many each way on the road, the player between; empty without a player
/// @param lap by which metres become seconds (ms)
std::vector<ListRow> nearRows(const RaceState& race, double lapLength, std::optional<double> lap,
                              std::optional<double> fastest, std::size_t each);
/// "PIT", "PIT 2.4", or empty for a car that isn't in the pit lane (`pitGapText`)
std::string pitWord(const ListRow& row);

/// "01:23.456", "--:--.---": with the minutes' two digits
std::string wideLapTime(std::optional<double> ms);
/// "01:02:05"
std::string longClock(double seconds);

/// A car next to the player's in the order, as Head to Head has it
struct Neighbour {
    std::size_t car = 0;
    int position = 0;
    std::string best{};
    std::string last{};
    /// "1.2s", "01:12.300" over a minute, "2L"
    std::string gap{};
    /// Of the last laps, "−0.66s" when the player's was quicker, or "N/A"
    std::string delta{};
    /// -1 the player's was quicker, 1 not, 0 unknown
    int slower = 0;

    bool operator==(const Neighbour&) const = default;
};
struct HeadToHead {
    std::optional<Neighbour> ahead{};
    std::optional<Neighbour> behind{};
    int position = 0;
    std::string best;
    std::string last;

    bool operator==(const HeadToHead&) const = default;
};
/// @param best, last the player's own (ms)
HeadToHead headToHead(const RaceState& race, std::optional<double> best, std::optional<double> last);
/// "+0.21s", "−0.09s"
std::string shortDelta(std::optional<double> seconds);
/// Left when the race ends, of so much on board (kg); none without a race over laps
std::optional<double> fuelAtFlag(double fuel, std::optional<double> perLap, const RaceState* race);

/// Where cars alongside overlap the player's: from its tail (0) to its nose (100)
struct Alongside {
    double from = 0.0;
    double to = 0.0;

    bool operator==(const Alongside&) const = default;
};
struct BothSides {
    std::optional<Alongside> left{};
    std::optional<Alongside> right{};

    bool operator==(const BothSides&) const = default;
};
BothSides alongside(std::span<const RadarBlip> cars);

/// The pedals of the last seconds, for the traces that these layouts draw
class PedalTrail {
public:
    struct Sample {
        // 0 to 1
        double throttle = 0.0;
        double brake = 0.0;
        // What the electronics let through
        double throttleOut = 0.0;
        double brakeOut = 0.0;
        double clutch = 0.0;
        double force = 0.0;
        double lock = 0.0;
        double spin = 0.0;

        bool operator==(const Sample&) const = default;
    };
    struct Point {
        double at = 0.0;
        Sample sample;
    };
    /// @param now in ms, never less than before
    void add(const Sample& sample, double now);
    void clear() { points_.clear(); }
    /// The oldest first; one before the window is moved to its start, and the last holds until now
    std::vector<Point> last(double now, double span) const;

    static constexpr double kKept = 5000.0;

private:
    std::vector<Point> points_;
};

} // namespace lcd::hud
