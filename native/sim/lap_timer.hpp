#pragma once

#include "sim/track.hpp"

#include <array>
#include <optional>

namespace lcd {

/// Milliseconds, as the web version counts them
struct LapTimes {
    /// The lap being driven, from 1
    int lap = 1;
    double now = 0.0;
    std::optional<double> last;
    /// Only of laps that count
    std::optional<double> best;
    bool lastCounts = true;
    /// Of the lap being driven
    bool counts = true;
    /// Before the first time over the line, which starts the clock
    bool outLap = false;
    /// The last time through each. 0 before
    std::array<double, 3> sectors{};
    std::array<std::optional<double>, 3> bestSectors;
    // km/h
    double topSpeed = 0.0;
    double topSpeedEver = 0.0;
};

/// Notices a car that leaves out a part of the circuit, where its place jumps ahead. Jumps where two roads
/// meet or cross come back, and don't count.
class CutWatch {
public:
    void reset();
    /// @param moved along the lap since the last time (m)
    /// @return whether it has just been sure of a cut
    bool update(double moved, double seconds);
    /// Decides now, as at the finish line
    bool settle();
    /// The car has jumped, and it isn't decided yet
    bool pending() const { return pending_ != 0.0; }

private:
    double pending_ = 0.0;
    double since_ = 0.0;
};

/// Times laps and sectors by the car's place along the lap (the web's `updateTiming`)
class LapTimer {
public:
    /// @param track has to live as long
    explicit LapTimer(const Track& track) : track_(track) {}

    /// On the grid: the clock starts at 0
    /// @param race before a race's start, when a car that stands past the line starts its first lap there,
    /// and earlier times are forgotten
    void start(double s, bool race);
    /// The car was put elsewhere, so this lap doesn't count
    void moved();
    /// The car was put back where it might have driven, as in its pit box: this lap doesn't count, but an out-lap
    /// stays one
    void putBack();
    /// The same, back at an earlier moment
    /// @param lap, outLap as they were then, where that is known
    void goBack(std::optional<int> lap, std::optional<bool> outLap);
    /// This lap doesn't count
    void spoil() { times_.counts = false; }
    /// While it is so, a lap that ends doesn't count: whether the car left the track is still open
    void setUndecided(bool undecided) { undecided_ = undecided; }
    /// And where it is now. After `start`, `moved`, `putBack` and `goBack`
    void standAt(double s);

    /// @param speed forwards (m/s)
    void update(double s, double speed, double seconds);
    /// Outside the track limits, or not. After `update`
    void look(double speed, bool offTrack);
    /// Call before `update`: time that has passed
    void pass(double milliseconds) { time_ += milliseconds; }

    const LapTimes& times() const { return times_; }

private:
    void finishSector(int sector);
    void finishLap(double speed);
    /// Shorter laps aren't taken for one
    double shortestLap() const;

    const Track& track_;
    LapTimes times_;
    CutWatch cuts_;
    double time_ = 0.0;
    double lapStart_ = 0.0;
    double sectorStart_ = 0.0;
    double lastS_ = 0.0;
    int lastSector_ = 1;
    /// The next time over the line only starts the clock
    bool lineStarts_ = true;
    /// The first lap began past the line
    bool shortStart_ = false;
    // On a hill climb
    bool running_ = false;
    bool restingAtStart_ = false;
    bool undecided_ = false;
};

} // namespace lcd
