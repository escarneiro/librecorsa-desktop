#include "core/jsmath.hpp"
#include "sim/vehicle.hpp"
#include "sim/vehicle_parts.hpp"

#include <algorithm>
#include <cmath>

// The electronics of a car's own that the web version doesn't have

namespace lcd {

ControlReadings Vehicle::controlReadings(const DriverInput& input) const {
    const std::array<VehicleWheel, 4>& wheels = state_.wheels;
    ControlReadings out{};
    const auto put = [&](ControlInput which, double value) {
        out[static_cast<std::size_t>(which)] = std::isfinite(value) ? value : 0.0;
    };
    const auto angle = [&](std::size_t i) { return wheels[i].slipAngle * kDegrees; };
    const auto most = [&](std::size_t a, std::size_t b) { return std::max(std::abs(angle(a)), std::abs(angle(b))); };

    put(ControlInput::Throttle, input.throttle);
    put(ControlInput::Brake, input.brake);
    put(ControlInput::Gear, state_.drive.gear);
    put(ControlInput::Speed, speed() * 3.6);
    put(ControlInput::Rpm, engineRpm());
    const auto [left, right] = driven();
    double mostSlip = std::max(wheels[left].slipRatio, wheels[right].slipRatio);
    double meanSlip = 0.5 * (wheels[left].slipRatio + wheels[right].slipRatio);
    if (car_.fourWheelDrive) {
        const auto [otherLeft, otherRight] = notDriven();
        mostSlip = std::max({mostSlip, wheels[otherLeft].slipRatio, wheels[otherRight].slipRatio});
        meanSlip = 0.5 * meanSlip + 0.25 * (wheels[otherLeft].slipRatio + wheels[otherRight].slipRatio);
    }
    put(ControlInput::MostSlipRatio, mostSlip);
    put(ControlInput::MeanSlipRatio, meanSlip);
    put(ControlInput::LateralG, std::abs(state_.lateralG));
    put(ControlInput::SteeringAngle, input.steer * lock() * car_.chassis.steeringRatio * kDegrees);
    put(ControlInput::Oversteer, 0.5 * (std::abs(angle(2)) + std::abs(angle(3)) - std::abs(angle(0)) - std::abs(angle(1))));
    put(ControlInput::MostFrontSlip, most(0, 1));
    put(ControlInput::MeanFrontSlip, 0.5 * (angle(0) + angle(1)));
    put(ControlInput::MostRearSlip, most(2, 3));
    put(ControlInput::MeanRearSlip, 0.5 * (angle(2) + angle(3)));
    const double front = wheels[0].spin + wheels[1].spin;
    put(ControlInput::RearSpeedRatio, front != 0.0 ? (wheels[2].spin + wheels[3].spin) / front : 0.0);
    const double load = wheels[0].load + wheels[1].load;
    const double share = load > 0.0 ? wheels[0].load / load : 0.5;
    put(ControlInput::LeftLoadShare, share);
    put(ControlInput::RightLoadShare, 1.0 - share);
    return out;
}

void Vehicle::runControls(const DriverInput& input) {
    if (!controls_.locking.exists() && !controls_.brakeShare.exists() && !controls_.rearSteer.exists() &&
        !controls_.turningBrake.exists())
        return;
    const ControlReadings now = controlReadings(input);
    if (controls_.locking.exists())
        controlled_.locking = std::max(0.0, controls_.locking.step(now, kVehicleStep));
    if (controls_.brakeShare.exists())
        controlled_.brakeShare = std::clamp(controls_.brakeShare.step(now, kVehicleStep), 0.0, 1.0);
    if (controls_.rearSteer.exists())
        controlled_.rearSteer = controls_.rearSteer.step(now, kVehicleStep);
    if (controls_.turningBrake.exists())
        controlled_.turningBrake = controls_.turningBrake.step(now, kVehicleStep);
}

void Vehicle::resetControls() {
    controlled_ = {};
    for (RunningControl* control :
         {&controls_.locking, &controls_.brakeShare, &controls_.rearSteer, &controls_.turningBrake})
        control->reset();
}

} // namespace lcd
