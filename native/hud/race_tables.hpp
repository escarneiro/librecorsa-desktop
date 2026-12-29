#pragma once

#include "sim/lap_delta.hpp"
#include "sim/race.hpp"

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <vector>

/// The order of a race as the HUD writes it: the order window with its flag and the cars on the map (the
/// web's `BladeOrder.tsx`), and the in-car menu's sheets of who is near and who is where (`mfd-data.ts`,
/// `mfd/InfoSheets.tsx`). Cars are known by `RaceState::Standing::car`. UTF-8.
namespace lcd::hud {

/// Seconds without a sign: to 3 places under 10 where asked for, else to 1; from 100 on "1:40"
std::string formatGap(double seconds, bool precise = false);
/// What is left of a race over a time ("38:12"), as long as its last lap isn't known
std::optional<std::string> raceClock(const RaceState& race);

/// The block in the order window's header, and what else it says
struct RaceHeader {
    enum class Flag {
        /// At the lights
        None,
        Green,
        /// The player's own last lap
        FinalLap,
        Finish,
        Disqualified,
        Retired,
        SafetyCar,
        DoubleYellow,
        Yellow,
        Blue
    };
    Flag flag = Flag::None;
    std::string word;
    /// Behind the safety car: the seconds to spare
    std::string note;
    /// "Lap 3", "5 laps" at the lights, or a clock; and "/ 5" beside it
    std::string counter;
    std::string of;
    /// The counter is lit
    bool lastLap = false;

    bool operator==(const RaceHeader&) const = default;
};
RaceHeader raceHeader(const RaceState& race);

/// Whom the order window's gaps are to
enum class GapsTo { Player, Leader };

struct OrderRow {
    std::size_t car = 0;
    int position = 0;
    bool player = false;
    bool out = false;
    bool finished = false;
    double penalty = 0.0;
    CompoundSlot tyres = CompoundSlot::Soft;
    /// Which way the gap goes: 1 is to the player's good, -1 isn't, 0 for neither
    int trend = 0;
    std::string gap;
    std::string last;

    bool operator==(const OrderRow&) const = default;
};
struct OrderWindow {
    std::vector<OrderRow> rows;
    /// Some are left out under the leader
    bool broken = false;

    bool operator==(const OrderWindow&) const = default;
};
/// The leader and the four round the player; empty without a player
OrderWindow orderWindow(const RaceState& race, GapsTo gaps);

/// The others on the map, the last one first: the front is drawn over it
struct MapCar {
    std::size_t car = 0;
    int position = 0;
    /// Of a lap
    double progress = 0.0;
    bool out = false;
    bool inPits = false;
    /// The first that is still running
    bool leads = false;
    /// Whole laps ahead of the player's, to the nearest
    int laps = 0;
};
std::vector<MapCar> mapCars(const RaceState& race, double lapLength);
/// A number on this colour is dark
bool darkInkOn(std::uint32_t colour);

/// A car near the player on the road, whatever its place in the race
struct RelativeCar {
    std::size_t car = 0;
    bool player = false;
    int position = 0;
    /// Metres and seconds, + for ahead
    double distance = 0.0;
    double gap = 0.0;
    /// So many laps ahead in the race
    int laps = 0;
    CompoundSlot tyres = CompoundSlot::Soft;
    bool inPits = false;
};
/// The farthest ahead first, the player between, at most so many each way
/// @param s of the player along the lap, and `speed` m/s
/// @param best the player's best lap, by which the time between two places is known. nullptr without one
std::vector<RelativeCar> relativeCars(const RaceState& race, double s, double speed, double lapLength,
                                      const LapDeltaTracker* best, std::size_t each = 3);

/// How much farther away each car got over the last lap (s), seen as the player crosses the line
class GapTrends {
public:
    /// @param runId another one forgets them
    void update(const std::vector<RelativeCar>& cars, int lap, std::uint64_t runId);
    /// It is another lap than in the last update, so the next one needs all cars
    bool due(int lap, std::uint64_t runId) const { return lap_ != lap || run_ != runId; }
    std::optional<double> of(std::size_t car) const;

private:
    std::map<std::size_t, double> gaps_;
    std::map<std::size_t, double> grew_;
    std::optional<int> lap_;
    std::optional<std::uint64_t> run_;
};

struct RelativeSheet {
    struct Row {
        std::size_t car = 0;
        bool player = false;
        int position = 0;
        CompoundSlot tyres = CompoundSlot::Soft;
        /// "+1L", or empty
        std::string laps;
        bool inPits = false;
        std::string gap;
        /// Over a lap, or empty; and whether that is good
        std::string trend;
        bool good = false;
        /// Within a second: 1 ahead, -1 behind
        int close = 0;

        bool operator==(const Row&) const = default;
    };
    /// Empty without another car
    std::vector<Row> rows;
    /// Whom the player catches, or who is ahead
    std::string ahead;
    bool catching = false;
    /// Who catches the player, or who is behind
    std::string behind;
    bool caught = false;

    bool operator==(const RelativeSheet&) const = default;
};
RelativeSheet relativeSheet(const std::vector<RelativeCar>& cars, const GapTrends& trends,
                            std::span<const std::string> codes);
/// The closed menu's: who is next, ahead and behind
std::array<std::string, 2> relativeSummary(const std::vector<RelativeCar>& cars,
                                           std::span<const std::string> codes);

/// Lines under the leader, who always shows
inline constexpr int kStandingsRows = 7;
/// Which of the standings show, and how far they scroll each way
struct StandingsWindow {
    int start = 1;
    int least = 0;
    int most = 0;
    bool operator==(const StandingsWindow&) const = default;
};
/// @param me the player's place from 0
/// @param scroll lines away from it
StandingsWindow standingsWindow(int count, int me, int scroll);

struct StandingsSheet {
    struct Row {
        std::size_t car = 0;
        bool player = false;
        int position = 0;
        /// Places since the start
        int gained = 0;
        CompoundSlot tyres = CompoundSlot::Soft;
        /// "2 stops", or empty
        std::string stops;
        std::string best;
        /// It is the race's best
        bool fastest = false;
        std::string gap;

        bool operator==(const Row&) const = default;
    };
    std::vector<Row> rows;
    /// Some are left out under the leader
    bool broken = false;
    /// Who has the fastest lap, and its time; empty before one
    std::string fastest;
    /// "2–8 of 12"
    std::string range;

    bool operator==(const StandingsSheet&) const = default;
};
StandingsSheet standingsSheet(const RaceState& race, int scroll, std::span<const std::string> codes);

/// The page after the race (the web's `RaceResults.tsx`)
struct ResultSheet {
    struct Row {
        std::size_t car = 0;
        bool player = false;
        int position = 0;
        /// Places since the start; none for a car that is out
        std::optional<int> gained{};
        int laps = 0;
        double penalty = 0.0;
        /// The winner's time, the others' gaps to it, or how else it is
        std::string time;
        enum class Tone { Plain, Lapped, Running, Lost } tone = Tone::Plain;
        /// Why it is out, or empty
        std::string why;
        std::string best;
        bool fastest = false;

        bool operator==(const Row&) const = default;
    };
    std::vector<Row> rows;
    /// "Out of the race" and "DNF · Barrier impact", or empty
    std::string out;
    std::string badge;
    /// Not by a retirement
    bool disqualified = false;
    std::string laps;
    /// "Final", "Provisional" or "Race in progress"
    std::string state;
    /// The player's own: "P4" or "DNF", "of 12" or why, "Started P7"
    std::string place;
    std::string detail;
    std::string started;

    /// The player's row
    const Row* mine() const;
    bool operator==(const ResultSheet&) const = default;
};
ResultSheet resultSheet(std::span<const RaceResult> results, std::optional<int> laps, bool closed);

} // namespace lcd::hud
