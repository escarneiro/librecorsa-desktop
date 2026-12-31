#pragma once

#include <limits>
#include <optional>
#include <vector>

namespace lcd {

/// A car's laps: counted over the start line, each once (the web's `LapClock`)
class LapClock {
public:
    explicit LapClock(double length) : length_(length) {}

    /// On the grid, or wherever it starts. Behind the line its distance is negative
    void start(double s);

    /// When the car's race is over
    struct Finish {
        /// Once it has done so many laps
        double laps = std::numeric_limits<double>::infinity();
        /// The chequered flag is out: the next time that it crosses the line
        bool flag = false;
    };
    /// @param now seconds since the start
    /// @returns whether it has just completed a lap. After the flag none counts any more
    bool update(double s, double now, const Finish& finish);
    /// The same where nobody counts them
    bool update(double s, double now) { return update(s, now, Finish{}); }

    /// The lap being driven is never the best
    void spoil() { spoilt_ = true; }
    /// Back to an earlier moment: laps completed since then never were
    /// @param s where the car was
    /// @param now that moment, seconds since the start
    /// @param distance as `distance()` was then, if that is known; it is put right by `s`
    void goBack(double s, double now, std::optional<double> distance);

    /// Back in a race after this program had ended: at this place, so far along the race. The lap being
    /// driven began now and is never the best
    /// @param laps the times of those done so far, as far as anybody knows them (ms)
    void resume(double s, double distance, double now, const std::vector<std::optional<double>>& laps,
                std::optional<double> best);
    /// The race turns out to have ended after so many laps, which it has done already
    /// @returns whether that was its finish
    bool finishAfter(int laps);

    /// Metres since the line at the start
    double distance() const { return distance_; }
    double startedAt() const { return startedAt_; }
    int laps() const { return laps_; }
    /// So many it had completed at that moment
    int lapsBy(double now) const;
    /// The place that it was last told of
    double lastPlace() const { return s_; }
    // Whole milliseconds. Without laps too short to be one
    std::optional<double> last() const { return last_; }
    std::optional<double> best() const { return best_; }

    /// When it took the flag (seconds since the start), and after how many laps
    std::optional<double> finishedAt() const { return finishedAt_; }
    int finishLaps() const { return finishLaps_; }

private:
    double length_;
    double s_ = 0.0;
    double distance_ = 0.0;
    double startedAt_ = 0.0;
    double lapFrom_ = 0.0;
    int laps_ = 0;
    std::optional<double> last_;
    std::optional<double> best_;
    std::optional<double> finishedAt_;
    int finishLaps_ = 0;
    struct Crossing {
        int laps;
        double at;
        /// ms; none for one that nobody timed
        std::optional<double> lap;
        bool counts;
    };
    void note(const Crossing& crossing);
    std::vector<Crossing> crossings_;
    bool spoilt_ = false;
};

} // namespace lcd
