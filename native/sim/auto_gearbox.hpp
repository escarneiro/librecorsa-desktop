#pragma once

#include "sim/car_data.hpp"

#include <limits>

/// When a gearbox shifts by itself, and how the driver's own shifts hold it back (the web's
/// `auto-gearbox.ts`)
namespace lcd {

/// The car as the gearbox sees it. Speeds are the engine's, in rpm.
struct AutoShiftInput {
    int gear = 1;
    int topGear = 1;
    /// What shifting up goes by
    double engine = 0.0;
    // That the road would turn it at: in this gear, and in the one below
    double road = 0.0;
    double roadBelow = 0.0;
    double throttle = 0.0;
    double brake = 0.0;
    /// Seconds
    double sinceUp = std::numeric_limits<double>::infinity();
    double sinceDown = std::numeric_limits<double>::infinity();
    /// At least one driven wheel
    bool onGround = true;
    /// The driven wheels, past their grip
    bool spinning = false;
};

/// The driver's last shift, as long as it holds the gearbox back: after a shift up it doesn't shift down
/// until the driver brakes or lifts, and after a shift down it doesn't shift up for a second
struct OwnShift {
    /// 1 up, -1 down, 0 none
    int direction = 0;
    int gear = 0;
    /// Seconds
    double left = 0.0;
};
OwnShift ownShift(int direction, int gear);

/// The slowest that an engine turns in gear before the gearbox shifts down whatever the pedals (rpm)
double labouringRpm(const GearboxData& gearbox);
/// A shift down leaves the engine this far from shifting up again (rpm)
inline constexpr double kShiftMargin = 300.0;

/// 1 to shift up, -1 down, 0 to stay
int autoShift(const AutoShiftInput& car, const GearboxData& gearbox, OwnShift& own);

} // namespace lcd
