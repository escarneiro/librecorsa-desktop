#pragma once

#include "sim/car_control.hpp"
#include "sim/car_data.hpp"
#include "v4/car_state.hpp"

#include <optional>
#include <string>
#include <vector>

// The electronics of a converted car's own (its physics file's `desktop` part, step A.2) on physics V4, which
// upstream doesn't have: the same tables as on V3 (`RunningControl`), read from the V4 car as it stands
// before each step. The differential's lock sets V4's preload, the brake share its bias. V4 has no rear
// steering and can't add brake torque to one wheel: a car with those is told of (`missing`) and drives
// without them

namespace lcd::v4 {

class OwnControls {
public:
    OwnControls() = default;
    /// `steeringRatio`: the car's (`ChassisData::steeringRatio`), for the steering wheel's angle
    OwnControls(const CarControls& controls, double steeringRatio);

    bool any() const { return locking_.exists() || brakeShare_.exists(); }
    /// What the car has that V4 can't do, by the physics file's names
    const std::vector<std::string>& missing() const { return missing_; }
    /// What the tables read, from the car and the driver's hands
    ControlReadings readings(const VehiclePhysics& car, const VehicleInputs& hands) const;
    /// Before the car's step of `dt` seconds
    void step(VehiclePhysics& car, const VehicleInputs& hands, double dt);
    /// As new, as when the car is put back somewhere. Before a step of a car made anew, for the garage's
    /// preload
    void reset();

private:
    RunningControl locking_;
    RunningControl brakeShare_;
    double steeringRatio_ = 0.0;
    /// The preload the car had before the first step, which the lock is added to
    std::optional<double> garagePreload_;
    std::vector<std::string> missing_;
};

} // namespace lcd::v4
