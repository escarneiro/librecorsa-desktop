#pragma once

#include "sim/lap_timer.hpp"
#include "sim/track_data.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <vector>

/// What a driven lap was like: how it compares with the best of the session, by sectors and corners (the
/// web's `LapRecorder`, lap-recorder.ts, without the recording itself, which ghosts and replays will want).
namespace lcd {

struct LapSummary {
    /// As the lap timer counts them
    int lap = 1;
    /// Whole milliseconds, as all here
    double time = 0.0;
    /// It counts: no track limits broken
    bool valid = true;
    /// It doesn't count for having touched a barrier
    bool touchedWall = false;
    /// The autopilot drove some of it, so it is nobody's best
    bool autopilot = false;
    /// To the best before it, + slower
    std::optional<double> toBest;
    bool best = false;
    std::array<double, 3> sectors{};
    /// Before this lap
    std::array<std::optional<double>, 3> bestSectors;
    /// The best sectors together, this lap's too
    std::optional<double> theoretical;
    // km/h
    double topSpeed = 0.0;
    double meanSpeed = 0.0;
    // Percent of the lap
    double fullThrottle = 0.0;
    double braking = 0.0;

    struct Corner {
        int number = 0;
        std::string name;
        /// The lowest through it (km/h), and the highest such of earlier laps
        double speed = 0.0;
        std::optional<double> best;
    };
    std::vector<Corner> corners;
};

/// Looks at the car each frame and, at the line, tells of the lap behind it. A lap is told of only if it was
/// seen from its start.
class LapRecorder {
public:
    /// @param turns the circuit's, in any order
    LapRecorder(double length, std::span<const Turn> turns);

    struct Frame {
        /// Another one: whatever the lap counter did, the line wasn't crossed
        std::uint64_t runId = 0;
        LapTimes times;
        /// Along the lap (m)
        double s = 0.0;
        /// km/h
        double speed = 0.0;
        double throttle = 0.0;
        double brake = 0.0;
        bool autopilot = false;
    };
    std::optional<LapSummary> update(const Frame& frame);
    /// The lap being driven was deleted for touching a barrier
    void touchedWall(int lap) { wallLaps_.insert(lap); }
    /// The lap being driven isn't told of
    void reset();

private:
    struct Sample {
        double t = 0.0;
        double s = 0.0;
        double speed = 0.0;
        double throttle = 0.0;
        double brake = 0.0;
    };
    struct Corner {
        Turn turn;
        /// To each side of the apex (m)
        double reach = 0.0;
        std::optional<double> best;
    };
    void beginLap(bool seen);
    void collect(const Frame& frame);
    std::optional<LapSummary> finishLap(const Frame& frame, double time, int lap);
    double between(double a, double b) const;

    double length_;
    /// In the lap's order
    std::vector<Corner> corners_;
    std::optional<double> best_;
    std::array<std::optional<double>, 3> bestSectors_;

    /// Of the last frame
    struct Before {
        int lap = 0;
        std::optional<double> last;
        double now = 0.0;
    };
    std::optional<Before> before_;
    std::optional<std::uint64_t> runId_;
    /// The lap being driven was seen from its start
    bool seen_ = false;
    bool valid_ = true;
    bool autopilot_ = false;
    std::vector<Sample> samples_;
    std::set<int> wallLaps_;
};

} // namespace lcd
