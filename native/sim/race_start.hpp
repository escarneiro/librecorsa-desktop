#pragma once

#include <array>
#include <cstddef>
#include <optional>

/// The start of a race for the player (the web's `race-start.ts`): held on the grid until the clutch is let
/// out, jump starts, the reaction to the lights, and how fast a rolling start may be.
///
/// Left out: the web's allowances for long frames and for cars put elsewhere under the lights. The drive's
/// thread knows neither.
namespace lcd {

// Added to the player's race for a start before the lights go out, or a rolling one that is too fast (s)
inline constexpr double kJumpPenalty = 5.0;
inline constexpr double kBigJumpPenalty = 10.0;

/// Engine speeds to hold through the lights, for a clutch let out in about 0.3 s (1/min)
/// @param measured the car's own, if anybody has tried
std::array<double, 2> launchRevs(const std::optional<std::array<double, 2>>& measured, double limiter);

/// Pedals from 0 to 1, where 1 is a clutch pressed down
struct LaunchPedals {
    double throttle = 0.0;
    double clutch = 0.0;
};

/// Keeps a car on its place on the grid with its engine running, until its driver lets the clutch out in gear
/// with the throttle up
class GridHold {
public:
    /// The hold begins
    void begin() { ready_ = false; }
    /// Before each step under the lights
    /// @param speed m/s
    /// @returns whether the car stays where it is
    bool keeps(double speed, bool inGear, const LaunchPedals& pedals);

private:
    /// The clutch was in or the throttle off since it began: only from there can a driver leave
    bool ready_ = false;
};

/// Watches a held car for a start before the lights go out: what counts is how far up the road it is
class JumpWatch {
public:
    void clear() { *this = {}; }
    /// One frame with the lights on
    /// @param s of the car, metres along a lap of `length`
    /// @param position among the cars, 1 for the first
    void watch(double s, double length, std::size_t position);
    bool jumped() const { return jumped_; }
    /// Far, or past a car that started ahead
    bool big() const { return big_; }
    /// Once the lights are out. Seconds, 0 for none
    double penalty() const { return !jumped_ ? 0.0 : big_ ? kBigJumpPenalty : kJumpPenalty; }

private:
    std::optional<double> from_;
    std::size_t position_ = 0;
    bool jumped_ = false;
    bool big_ = false;
};

/// From the lights going out to the driver's first move: the throttle going down, or in a start by hand the
/// clutch coming out
class ReactionWatch {
public:
    void clear() { *this = {}; }
    /// One frame
    /// @param lit the lights are on
    /// @param byHand the car is held for its driver's clutch. Only looked at while they are
    void watch(double seconds, bool lit, bool byHand, const LaunchPedals& pedals);
    /// Whole milliseconds. None for a driver who had moved before, or never did
    std::optional<double> time() const { return time_; }

private:
    bool acts(const LaunchPedals& pedals) const;

    bool lit_ = false;
    bool byHand_ = false;
    double heldClutch_ = 0.0;
    bool ready_ = false;
    std::optional<double> since_;
    std::optional<double> time_;
};

/// How fast the player may be before a rolling start's green flag
class FormationWatch {
public:
    void clear() { *this = {}; }
    /// One frame
    /// @param pace of the formation (m/s), none once the flag is green
    /// @param speed km/h
    /// @returns the seconds that this frame adds to the player's race
    double watch(double seconds, std::optional<double> pace, double speed);
    bool big() const { return big_; }
    /// Seconds in all
    double penalty() const { return !penalised_ ? 0.0 : big_ ? kBigJumpPenalty : kJumpPenalty; }

private:
    double punish(bool big);

    bool forming_ = false;
    /// km/h
    double limit_ = 60.0;
    // Too fast, and far too fast, for so long (s)
    double over_ = 0.0;
    double farOver_ = 0.0;
    bool penalised_ = false;
    bool big_ = false;
};

/// A rolling start on its way to the line
struct Formation {
    enum class Stage { Rolling, Ready, Three, Two, One };
    Stage stage = Stage::Rolling;
    /// m/s
    double pace = 0.0;
    /// The first car has so far to go (m)
    double toLine = 0.0;
};
/// How near the start is, by when the first car gets there. Never goes back
/// @param speed of the first car (m/s)
Formation::Stage formationStage(double toLine, double speed, double pace, Formation::Stage before);

/// The player's speed beside the formation's
struct FormationGauge {
    enum class Zone { Slow, Hold, Fast };
    Zone zone = Zone::Hold;
    /// Of its bar, from 0 to 1, where the formation's own speed is at `kMark`
    double filled = 0.0;
    bool operator==(const FormationGauge&) const = default;
    static constexpr double kMark = 1.0 / 1.15;
};
/// @param speed km/h
/// @param pace m/s
FormationGauge formationGauge(double speed, double pace);

/// How fast a rolling start is on a circuit (m/s): as its pit lane (km/h), where that has a sensible limit
double formationLimit(std::optional<double> pitLimit);

} // namespace lcd
