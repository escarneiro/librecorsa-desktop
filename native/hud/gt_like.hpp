#pragma once

#include "hud/blade.hpp"
#include "sim/pit_stop.hpp"
#include "sim/race.hpp"

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <vector>

/// What the web version's GT-Like and F1-Like layouts show and no other one does, worked out as they do (its
/// `gt-like/*.ts` and `game-style-parts.tsx`): the cars in the blind spot, how the gaps move over a lap, the
/// places won, the start's countdown, the stop, the rev counter's scale, the times just driven and the gear
/// for the next corner. UTF-8.
namespace lcd::hud {

/// How far a car overlaps the player's on each side, in three steps, 0 for none
struct BlindSpot {
    int left = 0;
    int right = 0;

    bool operator==(const BlindSpot&) const = default;
};
struct BesideCar {
    /// m from the player's, + right and ahead
    double x = 0.0;
    double z = 0.0;
};
BlindSpot blindSpot(std::span<const BesideCar> cars);

/// A panel on the screen, and where a side's arcs find room between them (px)
struct ScreenBox {
    double left = 0.0;
    double right = 0.0;
    double top = 0.0;
    double bottom = 0.0;
};
struct ArcBand {
    double top = 0.0;
    double height = 0.0;

    bool operator==(const ArcBand&) const = default;
};
/// @param from, to the arcs' column
/// @param want how high they would be
/// @returns none where there is no room for them
std::optional<ArcBand> arcBand(std::span<const ScreenBox> boxes, double from, double to, double screen,
                               double want);

/// How long a gap's bar is, 0 to 1 (s, either way)
double gapBar(double gap);

enum class GapTrend { Closing, Opening, Steady };

/// Each car's gap to the player beside the one at the same place a lap ago
class LapGapTrends {
public:
    /// In each frame of a race
    /// @param laps the player's since the start, 1.25 a quarter into the second
    /// @param gaps by car, to the player (s)
    void sample(std::uint64_t runId, double laps, const std::map<std::size_t, double>& gaps);
    /// None before it is known
    std::optional<GapTrend> of(std::size_t car, double gap) const;

private:
    static constexpr int kSlots = 16;
    struct Samples {
        std::array<double, kSlots> gap{};
        std::array<int, kSlots> lap{};
        std::optional<double> before;
    };
    std::map<std::size_t, Samples> cars_;
    std::int64_t slot_ = -1;
    std::optional<std::uint64_t> run_;
};

/// Who shows in its running order, as places from 0; none is the break under the first three
std::vector<std::optional<std::size_t>> gtOrder(std::size_t count, std::size_t me);

/// Notices the cars that the player passes on the road, and says so of one after the other
class Overtakes {
public:
    static constexpr double kShown = 4000.0;
    struct Card {
        /// Another one for each
        std::uint64_t id = 0;
        std::size_t car = 0;

        bool operator==(const Card&) const = default;
    };
    /// In each frame
    /// @param race nullptr outside one, which forgets everything
    void update(std::uint64_t runId, const RaceState* race, double lapLength, double nowMs);
    std::optional<Card> now(double nowMs);
    std::size_t waiting() const { return queue_.empty() ? 0 : queue_.size() - 1; }

private:
    struct Ahead {
        std::size_t car = 0;
        bool inPits = false;
    };
    std::vector<Ahead> ahead_;
    std::optional<std::uint64_t> run_;
    std::uint64_t next_ = 1;
    std::vector<Card> queue_;
    double shownAt_ = 0.0;
};

/// The start's ring
struct Countdown {
    enum class Kind { Wait, Lights, Rolling, Go };
    Kind kind = Kind::Wait;
    /// Round it, and how many are full
    int ticks = 0;
    int full = 0;
    /// In its middle
    std::optional<int> number;

    bool operator==(const Countdown&) const = default;
};
/// @param sinceGo ms since the race got under way
std::optional<Countdown> countdown(const RaceState& race, std::optional<double> sinceGo);
enum class CountdownCue { None, Pip, Go };
CountdownCue countdownCue(const std::optional<Countdown>& before, const std::optional<Countdown>& now);

/// The car is in the pit lane, in a race that goes on or outside one
bool pitPanelShown(const std::optional<PitReading>& pit, bool inLane, const RaceState* race);
struct StopTime {
    double seconds = 0.0;
    /// The crew's own, not a usual one
    bool exact = false;
};
StopTime stopTime(const PitReading& pit);
/// The speed on a bar that has the limit at `kLimitAt`
inline constexpr double kLimitAt = 0.8;
double limitBar(double kmh, double limit);

/// A round rev counter whose red begins at so many revs
struct DialScale {
    /// The last mark, and from one number to the next (rpm)
    double top = 0.0;
    double step = 0.0;
};
DialScale dialScale(double redline);
/// "8", "7.5"
std::string dialMark(double rpm);

/// A sector or a lap that has just been driven
struct TimingEvent {
    /// Another one each time
    std::uint64_t id = 0;
    /// From 1, 0 for the lap
    int sector = 0;
    double ms = 0.0;
    /// To the best that it had before
    std::optional<double> gap;
    /// Best (the session's), Gain (the player's) or Caution
    Tone mark = Tone::Caution;

    bool operator==(const TimingEvent&) const = default;
};
class TimingEvents {
public:
    static constexpr double kShown = 3000.0;
    /// In each frame
    /// @param lap counts up at the line
    void update(std::uint64_t runId, int lap, const BladeInputs& in, double nowMs);
    const std::optional<TimingEvent>& now() const { return event_; }

private:
    struct Seen {
        std::uint64_t run = 0;
        int lap = 0;
        int sector = 1;
        bool outLap = false;
        std::array<std::optional<double>, 3> bestSectors{};
        std::optional<double> best;
        std::optional<double> sessionBest;
    };
    std::optional<Seen> before_;
    std::uint64_t id_ = 0;
    std::optional<TimingEvent> event_;
    double since_ = 0.0;
};

/// What the braking guide says where the car is
struct CornerCall {
    /// km/h that the lap asks for there
    double target = 0.0;
    /// `brakingUrgency`
    double urgency = 0.0;
};

/// The gear for the corner ahead, by the gears that were driven already
class GearHint {
public:
    struct Frame {
        int gear = 0;
        double kmh = 0.0;
        double rpm = 0.0;
        /// How far the clutch is let in, 1 for all of it
        double grip = 1.0;
        /// Of the tyre that slips most
        double slip = 0.0;
        double throttle = 0.0;
        double brake = 0.0;
        /// Somebody else drives
        bool autopilot = false;
        CornerCall corner;
        /// The shift point
        double full = 0.0;
    };
    /// In each frame. @returns the gear, lower than the one that is in
    std::optional<int> update(const Frame& f);
    /// Another car
    void forget() { *this = {}; }

private:
    std::map<int, double> ratios_;
    std::optional<int> lowest_;
};

/// The braking point has come
bool brakeNow(const CornerCall& corner, bool autopilot, double kmh, double brake);

} // namespace lcd::hud
