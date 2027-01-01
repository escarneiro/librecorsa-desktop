#pragma once

#include "sim/slip_control.hpp"
#include "sim/vehicle.hpp"

#include <array>
#include <vector>

namespace lcd {

/// How the aids are set, with the slips that their levels 12 to 1 stand for. Without them a level is a share
/// of the tyre's peak, the same on every car.
struct AidDials {
    AidLevels levels;
    const std::vector<double>* traction = nullptr;
    const std::vector<double>* abs = nullptr;
};

/// Traction control and ABS: electronics that work the pedals better than the driver (the web's
/// `electronicAids` in `F12026CarSim.ts`). Once for each `Vehicle::step`, before it.
///
/// The player's own aids on a car that raced without them (none on its `pro` dials) are milder and slower
/// than a race car's, so that driving well by hand stays the quicker way. The autopilot's are the car's own.
///
/// For later, with the first car that has them: values of a car's own for the constants in the .cpp file.
class DriverAids {
public:
    /// Forgets what it did. For when the car is placed.
    void reset(const Vehicle& vehicle);

    /// Changes the throttle, and sets the ignition and what each brake gets
    /// @param along, sideways the car's acceleration in the step before (m/s²)
    void apply(DriverInput& input, const Vehicle& vehicle, const AidDials& dials, double along,
               double sideways);

    /// The shares that they let through now, 1 when they do nothing
    double traction() const { return traction_; }
    double brakes() const { return leastBraking_; }

    /// How far the steering was turned at the last picture, of its lock
    double steering = 0.0;

private:
    void limitSpin(DriverInput& input, const Vehicle& vehicle, const AidDials& dials, double sideways);
    void limitLocking(DriverInput& input, const Vehicle& vehicle, const AidDials& dials, double along);

    double traction_ = 1.0;
    double leastBraking_ = 1.0;
    std::array<AbsChannel, 4> channels_{};
    /// Of the cycle in which the pump lets pressure out, from 0 to 1
    double pumping_ = 0.0;
    /// Before the step (rad/s)
    std::array<double, 4> spins_{};
};

} // namespace lcd
