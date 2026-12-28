#pragma once

#include "sim/driven_car.hpp"
#include "sim/ffb_shaper.hpp"
#include "sim/force_meter.hpp"

#include <optional>

namespace lcd {

/// Where a steering wheel's force goes, from the drive's thread
class ForceOutput {
public:
    virtual ~ForceOutput() = default;
    /// After each step while the player drives with the wheel
    virtual void play(const FfbShaped& force) = 0;
    /// Nothing to play now: paused, waiting, or the player doesn't drive with the wheel. The wheel goes limp.
    virtual void release() = 0;
};

/// What the force feedback reads of a car after a step, as the web version's telemetry has it
/// @param throttle the driver's
FfbTelemetry ffbTelemetry(const DrivenCar& car, double throttle);

/// The rim's angle between two readings, a reading late: frames come seldom and unevenly, and a damper wants its
/// speed. Times are in seconds, from any start.
class RimPath {
public:
    void add(double degrees, double at);
    /// Nothing before the first reading
    std::optional<double> at(double moment) const;
    void reset();

private:
    std::optional<double> before_;
    double beforeAt_ = 0.0;
    std::optional<double> newest_;
    double newestAt_ = 0.0;
};

/// The force of a steering wheel worked out after each step of a driven car (the web's `worker-ffb.ts`)
class DriveForce {
public:
    FfbSettings settings;

    /// @param rim the rim's angle now (degrees, + to the right)
    /// @param carLock the car's steering wheel lock to lock (degrees)
    FfbShaped step(const DrivenCar& car, double throttle, std::optional<double> rim, double carLock);
    /// Out of the car: the next step starts afresh
    void reset();
    const ForceReading& meter() const { return meter_.reading(); }
    /// Another strength: what was measured with the last one counts no more
    void resetMeter();

private:
    void measure(const FfbShaped& force);

    /// The meter hears of the strongest of so many steps, some 60 times a second as the web version's
    static constexpr int kMeterSteps = 8;

    FfbShaper shaper_;
    ForceMeter meter_;
    double meterMs_ = 0.0;
    int measured_ = 0;
    // Of the steps since it last heard
    double strongest_ = 0.0;
    double strongestShaped_ = 0.0;
    double downforceComp_ = 0.0;
    /// The step's torque, as the one sample of it
    double sample_ = 0.0;
};

} // namespace lcd
