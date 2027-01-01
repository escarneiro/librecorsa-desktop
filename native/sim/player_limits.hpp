#pragma once

#include "sim/lap_delta.hpp"
#include "sim/lap_marks.hpp"
#include "sim/live_guide.hpp"
#include "sim/track_limits.hpp"

#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

namespace lcd {

class DrivenCar;
class Race;

/// The track limits of the player's own car, in a race or alone (what the web's `drive-session.ts` does with
/// its `TrackLimitsMonitor` after each step)
class PlayerLimits {
public:
    /// @param car, track have to live as long
    PlayerLimits(DrivenCar& car, const Track& track);
    PlayerLimits(const PlayerLimits&) = delete;
    PlayerLimits& operator=(const PlayerLimits&) = delete;

    /// The car starts anew
    /// @param rules of its race
    void newRun(std::optional<LimitsRules> rules = {});
    /// The car was put elsewhere
    void moved() { limits_.moved(); }
    /// The car is back at an earlier moment. After it was put there
    /// @param before its lap times until then
    void goBack(double seconds, const LapTimes& before);
    /// After its step, and the others'. A lap that breaks the rules doesn't count
    /// @param race that it is in: it gets the penalties
    void judge(double seconds, Race* race = nullptr);
    /// What a race knows of the car
    struct InRace {
        bool racing = false;
        /// 1 for the leader
        std::optional<std::size_t> position{};
        int lap = 1;
        /// All the others in it
        std::vector<LimitsRival> rivals{};
        /// It has just touched another car
        bool touched = false;
    };
    /// The same in a race that is worked out elsewhere
    /// @returns whether its lap doesn't count any more, by something it did just now
    bool judge(double seconds, const InRace& race) { return watch(seconds, &race); }

    LimitsReading reading() const { return limits_.reading(); }
    const TrackLimits& limits() const { return limits_; }
    /// Of its race so far
    const LapMarks& marks() const { return marks_; }

private:
    bool watch(double seconds, const InRace* race);
    std::optional<double> usualTime(double from, double to);

    DrivenCar& car_;
    const Track& track_;
    /// From here on the next lap goes too, and on the way to the first line from there (m along the lap)
    double lastCorner_;
    double flyingStart_;
    LapDeltaTracker laps_;
    std::uint64_t run_ = 0;
    /// Worked out when it is first asked for
    std::optional<CarGuides> guides_;
    TrackLimits limits_;
    LapMarks marks_;
};

} // namespace lcd
