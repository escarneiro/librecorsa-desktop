#pragma once

#include "hud/hud_format.hpp"
#include "hud/race_control.hpp"
#include "hud/race_tables.hpp"
#include "sim/pit_stop.hpp"
#include "sim/race.hpp"

#include <array>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <vector>

/// What the web version's ACC-Like layout shows and no other one does, worked out as it does (its
/// `gt-sim-data.ts`): the list of the cars near on the road or in the order, how their gaps move, the fuel,
/// the banner with everything race control says in turn, the colours of tyres and brakes, and how its parts
/// fit on the screen. UTF-8.
namespace lcd::hud {

/// A line of its list, which has as many whoever is there
struct AccRow {
    /// Else it is empty
    bool used = false;
    std::size_t car = 0;
    bool player = false;
    int position = 0;
    /// To the player's car (s, + ahead), or in the order; 0 for its own
    double gap = 0.0;
    /// Ahead in the race
    int laps = 0;
    bool inPits = false;

    bool operator==(const AccRow&) const = default;
};
/// So many each way on the road, the player in the middle; empty without a player
/// @param lap by which metres become seconds (ms)
/// @param inPits the player's car is in the pit lane
std::vector<AccRow> accRoad(const RaceState& race, double lapLength, std::optional<double> lap, bool inPits,
                            std::size_t each = 3);
/// The leader and those round the player
std::vector<AccRow> accOrder(const RaceState& race, GapsTo gaps, bool inPits, std::size_t rows = 7);
/// "+1.2", to a tenth, whole from 100 on; without the sign in the order
std::string accGap(double gap, bool road);

/// Whether each car's gap shrinks or grows, looked at once a second
class GapRates {
public:
    /// @param gap as `AccRow` has it
    /// @returns 1 to the player's good, -1 not, 0 while it holds
    int update(std::size_t car, double gap, int laps, double nowMs);
    void clear() { cars_.clear(); }

private:
    struct Seen {
        double gap = 0.0;
        double at = 0.0;
        int side = 0;
        int laps = 0;
        /// The gap's
        int grows = 0;
    };
    std::map<std::size_t, Seen> cars_;
};

struct AccFuel {
    /// That it lasts, and over at the flag of a race over laps (- short)
    std::optional<double> laps;
    std::optional<double> margin;
    bool low = false;

    bool operator==(const AccFuel&) const = default;
};
/// @param race nullptr outside one
/// @param progress of the lap, 0 to 1
AccFuel accFuel(double fuel, std::optional<double> perLap, const RaceState* race, double progress);

/// Something that the banner may say
struct BannerItem {
    enum class Kind {
        /// A place or time to give back
        GiveBack,
        SafetyCar,
        /// Race control has warned the player
        BlueWarned,
        Blue,
        Yellow,
        DoubleYellow,
        /// The track limits' decision
        Limits,
        /// Off the track, or not decided yet
        Review,
        /// Race control's other calls
        Call,
        /// On the way in to the pits
        Box,
        /// A stop that the race asks for is still to be made
        Stop
    };
    enum class Tone { Info, Caution, Loss, Gain, Neutral };
    Kind kind = Kind::GiveBack;
    Tone tone = Tone::Caution;
    /// It shows as long as it lasts; else it has its turn, once
    bool lasts = false;
    /// The highest first
    int priority = 0;
    /// Of what has a turn: which one it is
    std::uint64_t id = 0;
    /// `Limits` and `Call`
    std::shared_ptr<const LimitsCall> limits{};
    std::optional<RaceCall> call{};
    /// `Stop`: so many, and it is high time
    int stops = 0;
    bool urgent = false;
};
struct BannerNews {
    const LimitsReading& limits;
    /// Which decision `limits.call` is, another number for each
    std::uint64_t limitsId = 0;
    bool offTrack = false;
    /// nullptr outside a race
    const RaceState* race = nullptr;
    const PitReading* pit = nullptr;
};
std::vector<BannerItem> bannerItems(const BannerNews& news);

/// Who has the banner: the most important first, one after the other
class BannerQueue {
public:
    static constexpr double kHeld = 4000.0;
    static constexpr double kStale = 15000.0;
    struct View {
        std::optional<BannerItem> item;
        /// Behind it
        std::size_t waiting = 0;
    };
    /// In each frame
    View update(double nowMs, std::span<const BannerItem> items);

private:
    struct Queued {
        BannerItem item;
        double since = 0.0;
        std::optional<double> shownAt{};
    };
    using Key = std::pair<BannerItem::Kind, std::uint64_t>;
    std::vector<Queued> queue_;
    std::set<Key> seen_;
    std::deque<Key> order_;
};

/// The banner in words
struct BannerLine {
    BannerItem::Tone tone = BannerItem::Tone::Neutral;
    /// Of the interface's icons, or a flag's name (`race/Flag.qml`)
    std::string icon;
    std::string flag;
    std::string tag;
    std::string text;
    std::string detail;
    /// A number at its end, and whether that is good (1), bad (-1), to be watched (0) or only said (2)
    std::string number;
    int numberTone = 2;
    std::optional<LimitsMeter> meter{};
    /// What is left, 0 to 1
    std::optional<double> bar{};

    bool operator==(const BannerLine&) const = default;
};
/// @param limiterKey as it is called, or empty
/// @param nameOf a car by its place in the field
BannerLine bannerLine(const BannerItem& item, const BannerNews& news, SpeedUnit unit,
                      const std::string& limiterKey, const std::function<std::string(std::size_t)>& nameOf);

/// Cold, right, warm or hot
enum class HeatBand { Cold, Right, Warm, Hot };
HeatBand tyreBand(double celsius, const std::array<double, 2>& window);
HeatBand brakeBand(double celsius);
HeatBand pressureBand(double psi, double best);
/// @param worn %
HeatBand wearBand(double worn);

/// What stands where, for its size
struct AccShown {
    bool session = true;
    bool banner = true;
    /// The radar's own size, 0 without it
    double radar = 1.0;
    /// The wheel has its force's meter
    bool force = false;
};
/// Down to where it has the top centre, before its scale (px)
double accTopEnd(const AccShown& shown);
double accEdge(double width);
/// How far over the bottom's edge the radar's middle has to be, clear of what is at the bottom right (px);
/// none where it can stay in the middle of the screen
std::optional<double> accRadarLift(double width, double rowScale, double radarScale);
/// The size at which its parts don't run into each other, at most the player's own
double accFit(double size, double width, double height, const AccShown& shown);

} // namespace lcd::hud
