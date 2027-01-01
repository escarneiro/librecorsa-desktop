#pragma once

#include "content/model.hpp"
#include "core/matrix.hpp"
#include "sim/car_data.hpp"

#include <optional>

namespace lcd {

/// How far the underside of a car's model is above the floor that its physics drive on, at rest (the web's
/// `body-floor.ts`). Lowering the body by it, on its wheels, makes what is seen scrape when the physics do.
/// Nothing for a model without `BODY` or wheels, or with too little level underside to tell.
std::optional<double> floorGap(const Model& model, const CarData& car);

/// How a car's body, and all on it but its wheels, stands at rest against where the model has it
struct BodySeat {
    /// By this much lower, and with its nose this much further up (radians) about this place along the model
    double drop = 0.0;
    double tilt = 0.0;
    double about = 0.0;

    BodySeat(double lower = 0.0, double noseUp = 0.0, double at = 0.0)
        : drop(lower), tilt(noseUp), about(at) {}
    /// From the model's place for the body to that
    Matrix place() const;
};

/// As Assetto Corsa stands the car, where the converter noted it (`bodyRest`: how much higher than in the
/// model at each axle, scripts/cars/port_ac_car.py), else by floorGap as the web version. A mod's own floor
/// is only where its lift is measured, and can be anywhere.
BodySeat bodySeatOf(const Model& model, const CarData& car);

} // namespace lcd
