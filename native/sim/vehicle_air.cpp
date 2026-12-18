#include "core/jsmath.hpp"
#include "sim/vehicle_parts.hpp"

#include <cmath>

namespace lcd {

/// Drag, downforce and the push from the side
void Vehicle::pushAir(double time) {
    const AeroData& aero = car_.aero;
    const double wheelbase = car_.chassis.wheelbase;
    AirForces& out = state_.air;
    const auto onFloor = [&](double forwards) {
        return rotated({0.0, aero.floorHeight, forwards}, state_.orientation) + state_.position;
    };
    const std::array<VehicleWheel, 4>& w = state_.wheels;
    const AxleClearance front =
        axleClearance(onFloor(toFront_), groundUnderWheel(w[0]), groundUnderWheel(w[1]));
    const AxleClearance rear =
        axleClearance(onFloor(-toRear_), groundUnderWheel(w[2]), groundUnderWheel(w[3]));
    out.frontHeight = front.size;
    out.rearHeight = rear.size;
    const double middle = 0.5 * (front.size + rear.size);
    const double rake = js::atan2(rear.size - front.size, wheelbase) * kDegrees;
    const double pitch = rake - staticRake_;

    // Less of it behind another car, as the car's data has it
    const double wakeDrag = surroundings.wakeDrag;
    const double tow = wakeDrag == 1.0 ? 1.0 : 1.0 - aero.tow * (1.0 - wakeDrag);
    const double dragShare = tow * damage.drag;
    const double frontShare = surroundings.wakeFrontDownforce * damage.frontDownforce;
    const double rearShare = surroundings.wakeRearDownforce * damage.rearDownforce;

    const Vector3 air = state_.velocity - surroundings.wind;
    const double ahead = dot(air, axes_.forward);
    const double pressure = 0.5 * surroundings.airDensity * ahead * ahead;
    const double speed = length(air);
    const double follows = out.lagging ? airLagShare(time, wheelbase, speed) : 1.0;
    const double floorShare = rollDownforce(roadRoll(axes_.left, front.normal, rear.normal));
    out.yaw =
        std::abs(ahead) > 1.0 ? std::abs(js::atan2(dot(air, axes_.left), std::abs(ahead))) * kDegrees : 0.0;

    double down = 0.0;
    double frontDown = 0.0;
    double drag = aero.drag * dragShare;
    /// Moves `late` on towards `wanted` and gives what acts now
    const auto lagged = [&](double& late, double wanted) {
        late += (wanted - late) * follows;
        return wingResponse(wanted, late);
    };
    const auto press = [&](double force, double forwards) {
        down += force;
        addForce(axes_.up * -force, onFloor(forwards));
    };
    for (std::size_t i = 0; i < wings_.size(); i++) {
        const WingData& data = aero.wings[i];
        const Wing& wing = wings_[i];
        const double height = data.height == WingData::Height::Front  ? front.size
                              : data.height == WingData::Height::Rear ? rear.size
                                                                      : middle;
        const bool isFloor = data.place == WingData::Place::Floor;
        const double angle = isFloor ? rake : data.angle + pitch;
        double lift = wing.lift.at(angle) * wing.liftForHeight.at(height);
        if (isFloor)
            lift *= floorShare;
        const double share = data.place == WingData::Place::Front  ? frontShare
                             : data.place == WingData::Place::Rear ? rearShare
                                                                   : 0.5 * (frontShare + rearShare);
        const double force = pressure * lagged(out.wings[i], lift * data.area * share);
        drag += wing.drag.at(angle) * wing.dragForHeight.at(height) * data.area * dragShare;
        frontDown += force * ((data.forwards + toRear_) / wheelbase);
        press(force, data.forwards);
    }
    const double frontBody = pressure * lagged(out.frontBody, aero.frontLift);
    const double rearBody = pressure * lagged(out.rearBody, aero.rearLift);
    frontDown += frontBody;
    press(frontBody, toFront_);
    press(rearBody, -toRear_);

    const double dragForce = 0.5 * surroundings.airDensity * speed * speed * lagged(out.lateDrag, drag);
    out.lagging = true;
    if (speed > 1e-3)
        addForce(air * -(dragForce / speed),
                 rotated({0.0, aero.dragHeight.value_or(0.0), 0.0}, state_.orientation) + state_.position);

    const double sideways = sidePush(sideAir_, {.speed = air,
                                                .turning = state_.turning,
                                                .left = axes_.left,
                                                .up = axes_.up,
                                                .forward = axes_.forward,
                                                .density = surroundings.airDensity});
    if (sideways != 0.0)
        addForce(axes_.left * sideways,
                 rotated({0.0, sideAir_.up, sideAir_.forwards}, state_.orientation) + state_.position);
    out.downforce = down;
    out.frontDownforce = frontDown;
    out.drag = dragForce;
}

} // namespace lcd
