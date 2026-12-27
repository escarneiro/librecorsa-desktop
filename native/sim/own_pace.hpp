#pragma once

#include "sim/car_data.hpp"
#include "sim/track.hpp"

#include <optional>
#include <vector>

namespace lcd {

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
