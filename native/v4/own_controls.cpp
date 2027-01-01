#include "v4/own_controls.hpp"

#include <algorithm>
#include <cmath>

namespace lcd::v4 {

OwnControls::OwnControls(const CarControls& controls, double steeringRatio)
    : locking_(controls.locking), brakeShare_(controls.brakeShare), rearSteer_(controls.rearSteer),
      steeringRatio_(steeringRatio) {
    if (!controls.turningBrake.empty())
        missing_.emplace_back("turningBrakeNm");
}

ControlReadings OwnControls::readings(const VehiclePhysics& car, const VehicleInputs& hands) const {
    const VehicleTelemetry& t = car.telemetry;
    ControlReadings out{};
    const auto put = [&](ControlInput which, double value) {
        out[static_cast<std::size_t>(which)] = std::isfinite(value) ? value : 0.0;
    };
    const auto angle = [&](std::size_t i) { return t.slipAngle[i]; };
    const auto most = [&](std::size_t a, std::size_t b) {
        return std::max(std::abs(angle(a)), std::abs(angle(b)));
    };
    put(ControlInput::Throttle, hands.throttle);
    put(ControlInput::Brake, hands.brake);
    put(ControlInput::Gear, car.gear);
    put(ControlInput::Speed, car.velocity.length() * 3.6);
    put(ControlInput::Rpm, car.rpm());
    // The driven wheels: V4's config says which axle, and a car with four driven wheels counts all four as V3
    // does
    const bool front = car.config.drivenAxle.value_or(DrivenAxle::Rear) == DrivenAxle::Front;
    const std::size_t left = front ? 0 : 2;
    const std::size_t right = front ? 1 : 3;
    double mostSlip = std::max(t.wheelSr[left], t.wheelSr[right]);
    double meanSlip = 0.5 * (t.wheelSr[left] + t.wheelSr[right]);
    if (car.config.awd) {
        const std::size_t otherLeft = front ? 2 : 0;
        const std::size_t otherRight = front ? 3 : 1;
        mostSlip = std::max({mostSlip, t.wheelSr[otherLeft], t.wheelSr[otherRight]});
        meanSlip = 0.5 * meanSlip + 0.25 * (t.wheelSr[otherLeft] + t.wheelSr[otherRight]);
    }
    put(ControlInput::MostSlipRatio, mostSlip);
    put(ControlInput::MeanSlipRatio, meanSlip);
    put(ControlInput::LateralG, std::abs(t.latG));
    put(ControlInput::SteeringAngle,
        hands.steer * car.maxSteerRad * steeringRatio_ * (180.0 / 3.141592653589793));
    put(ControlInput::Oversteer,
        0.5 * (std::abs(angle(2)) + std::abs(angle(3)) - std::abs(angle(0)) - std::abs(angle(1))));
    put(ControlInput::MostFrontSlip, most(0, 1));
    put(ControlInput::MeanFrontSlip, 0.5 * (angle(0) + angle(1)));
    put(ControlInput::MostRearSlip, most(2, 3));
    put(ControlInput::MeanRearSlip, 0.5 * (angle(2) + angle(3)));
    const double frontSpin = t.wheelSpeed[0] + t.wheelSpeed[1];
    put(ControlInput::RearSpeedRatio,
        frontSpin != 0.0 ? (t.wheelSpeed[2] + t.wheelSpeed[3]) / frontSpin : 0.0);
    const double load = t.tyreLoadN[0] + t.tyreLoadN[1];
    const double share = load > 0.0 ? t.tyreLoadN[0] / load : 0.5;
    put(ControlInput::LeftLoadShare, share);
    put(ControlInput::RightLoadShare, 1.0 - share);
    return out;
}

void OwnControls::step(VehiclePhysics& car, const VehicleInputs& hands, double dt) {
    if (!any())
        return;
    const ControlReadings now = readings(car, hands);
    // As on V3: the table's Nm on top of what the garage left of the plates' preload (the registration sets
    // the plates' own to 0)
    if (locking_.exists()) {
        double& preload = car.config.differential.settings.preload;
        if (!garagePreload_)
            garagePreload_ = preload;
        preload = *garagePreload_ + std::max(0.0, locking_.step(now, dt));
    }
    if (brakeShare_.exists())
        car.setBrakeBias(std::clamp(brakeShare_.step(now, dt), 0.0, 1.0));
    if (rearSteer_.exists())
        rearSteerRad_ = rearSteer_.step(now, dt);
}

void OwnControls::applyRearSteer(VehiclePhysics& car) const {
    // V4 turns a wheel by its side's sign times its toe offset: -1 on the left. V3 takes `rearSteer` off both
    car.damageToeRad[2] += rearSteerRad_;
    car.damageToeRad[3] -= rearSteerRad_;
}

void OwnControls::reset() {
    locking_.reset();
    garagePreload_.reset();
    brakeShare_.reset();
    rearSteer_.reset();
    rearSteerRad_ = 0.0;
}

} // namespace lcd::v4
