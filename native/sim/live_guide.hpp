#pragma once

#include "sim/car_data.hpp"
#include "sim/speed_plan.hpp"

#include <cstdint>
#include <map>
#include <optional>

/// The braking guide the player is shown, following the grip and the mass the car has now (the web's
/// `live-braking-guide.ts`): its own is for new, warm tyres and its usual fuel. Nothing that drives a car
/// reads it.
namespace lcd {

/// How the car is now
struct GuideReading {
    /// The tyres', of what they were planned with
    double grip = 1.0;
    /// kg, with its fuel
    double mass = 0.0;
    /// What the water on the racing line leaves its tyres of the planned grip, in twentieths
    /// (`WetGuideShare`)
    int share = 20;
};

/// That share as it is followed: whole twentieths, and none for a moment between two of them, as each asks
/// for a new plan (the web's `refreshBrakingGuide`)
class WetGuideShare {
public:
    /// @param grip from 0 to 1
    /// @param tyresChanged it is then taken as it is
    void follow(double grip, bool tyresChanged = false);
    int twentieths() const { return share_; }

private:
    int share_ = 20;
};

/// A car's own guides on a circuit, for each share of its grip. Working one out takes some milliseconds.
class CarGuides {
public:
    /// @param samples have to live as long
    CarGuides(const CarData& car, std::span<const TrackSample> samples);
    /// Stays at its place as long as this lives
    /// @param share in twentieths
    const BrakingGuide& at(int share);

private:
    SpeedModel car_;
    RacingLine line_;
    std::span<const TrackSample> samples_;
    std::map<int, BrakingGuide> made_;
};

/// The grip and the mass that the guide follows, smoothed, so that a kerb or one corner's heat doesn't move
/// the line
class GuideCondition {
public:
    /// The next reading is taken as it is
    void reset() { *this = {}; }
    /// @param grip, massRatio of the planned car's; none, or one that isn't a number, changes nothing
    void update(std::optional<double> grip, std::optional<double> massRatio, double seconds);

    double grip() const { return grip_; }
    double massRatio() const { return massRatio_; }

private:
    double grip_ = 1.0;
    double massRatio_ = 1.0;
    bool begun_ = false;
};

/// A guide for the car with another grip and mass, worked out from its own without planning anew
/// @param grip, massRatio of the planned car's; with 1 and 1 `out` is the same as `own`
void rescale(const BrakingGuide& own, double grip, double massRatio, BrakingGuide& out);

class LiveGuide {
public:
    /// @param own the car's; it has to stay as it is, at its place, while it is given
    /// @param follow otherwise the car's own is shown
    /// @returns the guide to show, until the next call
    const BrakingGuide& update(const BrakingGuide& own, const GuideReading& reading, double seconds,
                               bool follow);
    /// Another car or circuit: whatever was given may be gone
    void reset() { *this = {}; }

    /// How often it was worked out
    std::uint64_t solved() const { return solved_; }

private:
    GuideCondition condition_;
    const BrakingGuide* own_ = nullptr;
    BrakingGuide live_;
    // What `live_` was worked out for
    double grip_ = 1.0;
    double massRatio_ = 1.0;
    /// Since then (s)
    double since_ = 0.0;
    std::uint64_t solved_ = 0;
};

/// The lead that the car's own cue gives (s)
inline constexpr double kBrakeWarning = 0.65;

/// The guide's speed at a place of the lap (m/s)
/// @param s m along the lap
/// @param length the lap's
double plannedSpeed(const BrakingGuide& guide, double s, double length);

/// How urgent braking is at a place of the lap for a car that arrives there as fast as it is now: 0 for full
/// throttle, 0.35 to 0.95 to lift or get ready, 1 to brake at the latest there
/// @param s where the car is, and `at` the place (m along the lap)
/// @param speed m/s
/// @param length the lap's
/// @param warning how long before the last braking point it begins to warn (s)
double brakingUrgency(const BrakingGuide& guide, double length, double s, double speed, double at,
                      double warning = kBrakeWarning);

} // namespace lcd
