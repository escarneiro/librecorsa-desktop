#pragma once

#include "sim/car_pose.hpp"
#include "sim/driven_car.hpp"
#include "sim/surface.hpp"
#include "sim/tyre_slip.hpp"

#include <array>
#include <cstdint>

namespace lcd {

/// What others need of a driven car at one moment: to draw it, and for the instruments
struct DriveState {
    CarPose pose;
    /// Where and how it moves along the circuit
    CarPlace place;
    LapTimes times;
    /// rad/s, + forward
    std::array<double, kWheels> wheelSpeeds{};

    /// 0 is neutral, -1 reverse
    int gear = 0;
    double engineRpm = 0.0;
    /// kg
    double fuel = 0.0;
    // Shares that the aids leave: below 1 they are working
    double traction = 1.0;
    double brakes = 1.0;
    /// The player's levels of the aids
    AidLevels aids;
    bool autopilot = false;
    /// Each tyre's slip, as the web version's telemetry has it: the load in whole newtons, all on the road
    std::array<WheelSlip, kWheels> slips{};
    /// The pedals as the car took them, 0 to 1 (the aids' cuts come after)
    double throttle = 0.0;
    double brake = 0.0;
    bool stalled = false;
    /// How fast each wheel's suspension is compressed (m/s)
    std::array<double, kWheels> travelSpeeds{};
    /// What each wheel is on, or was last on when in the air
    std::array<Surface, kWheels> surfaces{};

    /// Steps of `kVehicleStep` since the drive began
    std::uint64_t steps = 0;
};

DriveState stateOf(const DrivenCar& car);
CarShape shapeOf(const CarData& car);

/// The pose a moment later, or earlier, if the car goes on as it does. For the time between steps and the
/// moment a picture is for: a few hundredths of a second at most.
CarPose carriedOn(const DriveState& state, double seconds);

} // namespace lcd
