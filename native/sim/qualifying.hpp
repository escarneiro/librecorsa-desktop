#pragma once

#include "sim/driven_car.hpp"

#include <array>
#include <cstddef>
#include <optional>
#include <span>
#include <vector>

/// Qualifying before a race against the computer's drivers: the player drives alone against a clock, and the best
/// clean lap makes the grid with the others' times (the web's `qualifying.ts`)
namespace lcd {

/// How long it may take (minutes), 0 for none
inline constexpr std::array kQualifyingMinutes{0, 5, 10, 15};

/// The session's clock and laps. A lap that the autopilot drove any of doesn't count, nor does one that broke the
/// track limits. When the time is up, a lap that can still count may be finished
class QualifyingClock {
public:
    enum class Stage { Running, LastLap, Done };

    /// The player's car after a step
    struct Frame {
        int laps = 0;
        /// The last whole lap (ms), and whether it counted
        std::optional<double> last{};
        bool lastCounts = true;
        /// The lap under way: its time so far (ms), and whether it is deleted already
        double now = 0.0;
        bool deleted = false;
        bool autopilot = false;
    };

    /// @param seconds that it lasts
    explicit QualifyingClock(double seconds) : seconds_(seconds) {}

    /// Not while the drive stands still
    Stage update(double seconds, const Frame& frame);
    /// The player has had enough: the lap under way doesn't count
    void end() { stage_ = Stage::Done; }

    Stage stage() const { return stage_; }
    /// Seconds left
    double left() const;
    /// The lap under way can still count
    bool counts() const { return !tainted_; }
    /// The best lap that counts (ms)
    std::optional<double> best() const { return best_; }

private:
    double seconds_;
    double passed_ = 0.0;
    Stage stage_ = Stage::Running;
    std::optional<double> best_;
    std::optional<int> laps_;
    double lapTime_ = 0.0;
    bool tainted_ = false;
};

/// For the screen, while it runs
struct QualifyingReading {
    double left = 0.0;
    /// The time is up, and the lap under way is the last
    bool lastLap = false;
    bool counts = true;
    std::optional<double> best{};
};

/// What the grid is made of
struct Qualified {
    /// The player's best lap (ms), if one counted
    std::optional<double> best{};
    /// A lap at full pace, from which the others' times are taken (ms). Without one the grid is the setup's
    std::optional<double> usual{};

    bool operator==(const Qualified&) const = default;
};

/// One of the others' laps (ms)
/// @param pace its own in the session, 1 for the full one
double qualifyingLap(double usual, double pace);
/// Who starts where: the quickest first, then those without a lap, as they come
/// @returns indices into `laps`
std::vector<std::size_t> qualifyingOrder(std::span<const std::optional<double>> laps);

/// A flying lap of the autopilot alone, at full pace in the dry: what the others' times are taken from. The web also has
/// the checked laps of its own circuits and cars for that, none of which runs here
class UsualLap {
public:
    /// A new car like that one, on its way to the line
    explicit UsualLap(const DrivenCar& like);

    /// Drives on for so many frames
    /// @returns whether it is done
    bool drive(int frames);
    bool done() const { return done_; }
    /// ms; none if it never got round
    std::optional<double> time() const { return time_; }

private:
    DrivenCar car_;
    int laps_;
    double driven_ = 0.0;
    bool done_ = false;
    std::optional<double> time_;
};

} // namespace lcd
