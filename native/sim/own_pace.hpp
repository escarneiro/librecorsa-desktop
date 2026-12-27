#pragma once

#include "sim/car_data.hpp"
#include "sim/track.hpp"

#include <optional>
#include <vector>

namespace lcd {

/// Of a car that nobody measured: the web's Formula 1 car's, as there
const MeasuredLimits& unmeasuredLimits();

/// What a car can do, in m/s², with a share of its grip used
class PlannedLimits {
public:
    /// @param measured has to live as long
    PlannedLimits(const MeasuredLimits& measured, double grip);

    /// @param pressing how much the road presses the car down (m/s²), at rest on level ground 9.81
    double cornering(double speed, double pressing) const;
    double braking(double speed, double pressing) const;
    /// On level ground
    double braking(double speed) const;
    double traction(double speed) const;
    double fastest() const { return fastest_; }

private:
    double held(const std::vector<double>& limit, double speed, double pressing) const;

    const MeasuredLimits& m_;
    double grip_;
    double pull_;
    double fastest_;
};

/// A lap of a line at a car's limits, at even places
struct DrivePlan {
    /// Between two of them (m)
    double step = 0.0;
    /// m/s
    std::vector<double> speeds;
    /// The line, in metres right of the road's middle, and how much that changes with each metre
    std::vector<double> offsets;
    std::vector<double> drift;
    // 1/m, positive to the right: the line's, and the road's own
    std::vector<double> bends;
    std::vector<double> roadBends;
};
/// Takes about 10 ms
DrivePlan planDrive(const Track& track, RacingLine line, const PlannedLimits& limits);

/// The speed a car is expected to carry at each place of its line round a circuit, with a driver who leaves a
/// little of its grip: its cornering, braking, traction and top speed (the web's `own-pace.ts`, on
/// `ai-track.ts`, `speed-plan.ts` and `ggv.ts`). A flying start is no faster than this, and in traffic a car
/// is slow, and in the way, by this.
class OwnPace {
public:
    /// Takes about 10 ms
    /// @param limits a car's that nobody measured are the web's Formula 1 car's, as there
    OwnPace(const Track& track, RacingLine line, const std::optional<MeasuredLimits>& limits);

    /// m/s, straight between the places that have one
    double at(double s) const;
    /// The same for a car that brakes early for its corners: slower than this, something is wrong with it
    double eased(double s) const;

private:
    double step_ = 0.0;
    std::vector<double> speeds_;
    std::vector<double> eased_;
};

/// All that a car's brakes give at a speed (m/s, m/s²)
double hardestBraking(const MeasuredLimits& limits, double speed);

} // namespace lcd
