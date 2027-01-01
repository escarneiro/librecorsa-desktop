#pragma once

#include "sim/car_setup.hpp"
#include "sim/ground.hpp"

#include <cstddef>
#include <memory>
#include <string>

// A car driven by another physics than the program's own (V3): physics V4 (`v4/vehicle_link`). It leaves its
// state in the vehicle's `VehicleState` at each step, so everything else of the game goes on reading that
namespace lcd {

class Vehicle;
struct CarData;
struct DriverInput;

class OtherPhysics {
public:
    virtual ~OtherPhysics() = default;

    // As `Vehicle`'s own, and each leaves its state in the vehicle's
    virtual void place(Vehicle& car, GroundPoint where, double heading, double speed, bool keepTyres) = 0;
    virtual void step(Vehicle& car, const DriverInput& input) = 0;
    /// New tyres, as `car.compounds[compound]`
    virtual void fitTyres(Vehicle& car, std::size_t compound) = 0;
    virtual void setColdPressure(Vehicle& car, std::size_t wheel, double pressure) = 0;
    virtual void refit(Vehicle& car) = 0;
    /// The garage's whole setup
    virtual void setGarage(Vehicle& car, const ChassisSetup& setup, AeroPackage package) = 0;
};

/// Makes a car's other physics, or none where it can't drive the car (which then drives on V3). `player`: the
/// player's own car, else one of the others, which may be driven in less detail
using OtherPhysicsMaker = std::unique_ptr<OtherPhysics> (*)(const CarData& car, bool player);

/// The cars made from now on drive on `maker`'s physics; none: on V3 again. Ignored after `forceOtherPhysics`
void useOtherPhysics(OtherPhysicsMaker maker);
/// As `useOtherPhysics`, for good: the command line's choice, which the settings don't change
void forceOtherPhysics(OtherPhysicsMaker maker);
bool otherPhysicsInUse();
/// None without one in use, or for a car it can't drive
std::unique_ptr<OtherPhysics> otherPhysicsFor(const CarData& car, bool player = true);

} // namespace lcd
