#pragma once

#include <cstdint>
#include <optional>
#include <vector>

namespace lcd {

struct LapRecording;

/// What the tracker reads of the car each time (the telemetry's fields of those names)
struct LapSample {
    double lapCount = 0.0;
    std::optional<double> lastLapTimeMs;
    std::optional<double> bestLapTimeMs;
    /// Along the lap
    double trackDistanceM = 0.0;
    double currentLapTimeMs = 0.0;
    /// A restart starts a new run
    std::uint64_t runId = 0;
};

/// Live delta to the best lap of this session (the web's `LapDeltaTracker`): the lap time is recorded every 10 m of
/// the current lap and compared with the best lap's trace at the same distance. Leave the out-lap out, as the web's
/// HUD does: no lap is timed there.
class LapDeltaTracker {
public:
    explicit LapDeltaTracker(double trackLengthM);

    /// Records the current lap's trace
    void update(const LapSample& t);
    /// Delta to the best lap (s, + is slower), or none until a complete lap has been timed. NaN for a NaN time
    std::optional<double> delta(double trackDistanceM, double currentLapTimeMs) const;
    /// Time into the best lap at a distance (ms, between the 10 m buckets), or none without one
    std::optional<double> referenceTimeMs(double distM) const;
    /// Best-lap time between two lap distances (s, over the line too), or none without a reference
    std::optional<double> referenceGapS(double fromM, double toM, double lapLengthM) const;
    /// Compares with this lap from now on, one kept from another day, say, until the session has a faster
    /// one; with none, again with the session's next best. The lap being driven goes on. (The web's HUD has
    /// only the session's.)
    void setReference(const LapRecording* lap);
    /// Of the lap given to `setReference` (ms)
    std::optional<double> referenceLap() const { return given_; }
    /// Forgets the reference and the lap in progress (another car: its laps are not comparable)
    void reset();
    bool hasReference() const { return best_.has_value(); }

private:
    void restartLap();
    /// A bucket's time, or none outside the trace (as an array read out of its range in JavaScript)
    static std::optional<double> at(const std::vector<double>& trace, double i);

    std::vector<double> current_;
    std::optional<std::vector<double>> best_;
    std::optional<double> lap_;
    std::optional<double> given_;
    double length_;
    /// The last bucket written (a double, as the web's: NaN from a NaN distance)
    double lastBucket_ = -1.0;
    std::optional<std::uint64_t> runId_;
};

} // namespace lcd
