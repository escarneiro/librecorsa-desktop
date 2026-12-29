#pragma once

#include "sim/car_pose.hpp"
#include "sim/lap_recording.hpp"

#include <array>
#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <vector>

/// A kept lap driven again as a ghost (the web's ghost-align.ts and `GhostPlayer`, lap-recorder.ts). A lap
/// from another version of a circuit is moved onto this one as GhostLab does it (bilel, MIT:
/// https://github.com/bilelky/GhostLab), and so is the ghost's fading near the player's car.
namespace lcd {

class Track;

/// How much of a ghost is seen, at most
inline constexpr double kGhostOpacity = 0.3;
/// How much of that is left so far from the player's car (m): it never fills the cockpit
double ghostFade(double metres);

struct FitPoint {
    double x = 0.0;
    double z = 0.0;
};

/// Turns the ground about a place, stretches it and moves it to another: first to `from`, then to `to`
struct GroundTransform {
    double turn = 0.0;
    double scale = 1.0;
    FitPoint from;
    FitPoint to;

    FitPoint operator()(const FitPoint& p) const;
};
/// The one that brings the points `a` nearest to those at the same places in `b`
GroundTransform fitGround(std::span<const FitPoint> a, std::span<const FitPoint> b);

/// Of a lap's samples, the share that is far from the road
double offRoadShare(const LapRecording& lap, const Track& track);

/// The lap on this version of its circuit: as it is if it was driven on it or fits it, else moved
struct AlignedLap {
    LapRecording lap;
    bool moved = false;
};
AlignedLap alignedTo(LapRecording lap, const Track& track);

/// The lap's numbers with each pose at its own time: laps recorded by older versions of the web's simulation
/// have some up to 50 ms off, and their ghosts would jerk
std::vector<double> steadied(const LapRecording& lap);

/// Plays a lap
class GhostPlayer {
public:
    explicit GhostPlayer(LapRecording lap);

    struct Moment {
        double time = 0.0;
        /// Along the lap (m)
        double s = 0.0;
        Vector3 position;
        Quaternion orientation;
        double kmh = 0.0;
        double throttle = 0.0;
        double brake = 0.0;
        /// -1 to 1, + to the right
        double steering = 0.0;
        double gear = 0.0;
    };
    /// At this time of the lap (s), or its end after it. None before its first sample
    std::optional<Moment> at(double seconds) const;

    const LapRecording& lap() const { return lap_; }

private:
    Moment sample(std::size_t i) const;

    LapRecording lap_;
    std::vector<double> played_;
};

} // namespace lcd
