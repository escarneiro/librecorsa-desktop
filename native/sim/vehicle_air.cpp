#include "core/jsmath.hpp"
#include "sim/vehicle_parts.hpp"

#include <algorithm>
#include <cmath>

namespace lcd {

/// The car's movement through the air and its stand over the road
struct Vehicle::Air {
    /// Against the air (m/s)
    Vector3 flow;
    double speed = 0.0;
    /// Of the air ahead (Pa)
    double pressure = 0.0;
    /// Degrees that it comes from the left
    double yaw = 0.0;
    /// Against the road (rad)
    double roll = 0.0;
    /// Degrees, nose down
    double rake = 0.0;
    // Of the usual, behind another car and after damage
    double drag = 1.0;
    double front = 1.0;
    double rear = 1.0;
};

/// A place on the floor, in the world
Vector3 Vehicle::onFloor(double forwards) const {
    return rotated({0.0, car_.aero.floorHeight, forwards}, state_.orientation) + state_.position;
}

/// Of its drag, by what other cars' air leaves it
double Vehicle::towShare() const {
    const double left = surroundings.wakeDrag;
    return left == 1.0 ? 1.0 : 1.0 - car_.aero.tow * (1.0 - left);
}

Vehicle::Opened Vehicle::opened() const {
    const std::optional<AeroData::Cooling>& step = car_.aero.cooling;
    if (!step)
        return {};
    const double front = setup.frontDuctSteps;
    const double rear = setup.rearDuctSteps;
    const double radiator = setup.radiatorSteps;
    return {.drag = front * step->frontDuctDrag + rear * step->rearDuctDrag + radiator * step->radiatorDrag,
            .front = front * step->frontDuctLift + 0.65 * radiator * step->radiatorLift,
            .rear = rear * step->rearDuctLift + 0.35 * radiator * step->radiatorLift};
}

double Vehicle::brakingLostToTow() const {
    const double share = towShare();
    return share < 1.0 && share > 0.05 ? (state_.air.drag * (1.0 - share)) / share / mass_ : 0.0;
}

/// @param frontPoint, rearPoint heights on the body whose clearance counts, at the axles
Vehicle::Air Vehicle::airNow(double frontPoint, double rearPoint) {
    const auto at = [&](double up, double forwards) {
        return rotated({0.0, up, forwards}, state_.orientation) + state_.position;
    };
    const std::array<VehicleWheel, 4>& w = state_.wheels;
    const AxleClearance front =
        axleClearance(at(frontPoint, toFront_), groundUnderWheel(w[0]), groundUnderWheel(w[1]));
    const AxleClearance rear =
        axleClearance(at(rearPoint, -toRear_), groundUnderWheel(w[2]), groundUnderWheel(w[3]));
    AirForces& out = state_.air;
    out.frontHeight = front.size;
    out.rearHeight = rear.size;

    Air air;
    air.rake = js::atan2(rear.size - front.size, car_.chassis.wheelbase) * kDegrees;
    air.roll = roadRoll(axes_.left, front.normal, rear.normal);
    // Less of it behind another car, as the car's data has it
    const double tow = towShare();
    air.drag = tow * damage.drag;
    air.front = surroundings.wakeFrontDownforce * damage.frontDownforce;
    air.rear = surroundings.wakeRearDownforce * damage.rearDownforce;
    if (const std::optional<AeroData::Sensitivity>& felt = car_.aero.sensitivity) {
        air.drag = tow * (1.0 - felt->damageDrag * (1.0 - damage.drag));
        air.front = 1.0 - felt->front * (1.0 - air.front);
        air.rear = 1.0 - felt->rear * (1.0 - air.rear);
    }

    air.flow = state_.velocity - surroundings.wind;
    const double ahead = dot(air.flow, axes_.forward);
    air.pressure = 0.5 * surroundings.airDensity * ahead * ahead;
    air.speed = length(air.flow);
    air.yaw =
        std::abs(ahead) > 1.0 ? js::atan2(dot(air.flow, axes_.left), std::abs(ahead)) * kDegrees : 0.0;
    out.yaw = std::abs(air.yaw);
    return air;
}

/// Drag, downforce and the push from the side
void Vehicle::pushAir(double time) {
    const AeroData& aero = car_.aero;
    if (aero.map)
        pushByMap(time, airNow(aero.map->frontPickup, aero.map->rearPickup), *aero.map);
    else
        pushByWings(time, airNow(aero.floorHeight, aero.floorHeight));
}

void Vehicle::pushByWings(double time, const Air& air) {
    const AeroData& aero = car_.aero;
    const double wheelbase = car_.chassis.wheelbase;
    AirForces& out = state_.air;
    const double middle = 0.5 * (out.frontHeight + out.rearHeight);
    const double follows = out.lagging ? airLagShare(time, wheelbase, air.speed) : 1.0;
    const double floorShare = rollDownforce(air.roll);

    double down = 0.0;
    double frontDown = 0.0;
    const Opened open = opened();
    double drag = (aero.drag + open.drag) * air.drag;
    const bool byParts =
        std::ranges::any_of(aero.wings, [](const WingData& wing) { return wing.dragHeight.has_value(); });
    const double bodyHeight = aero.dragHeight.value_or(0.0);
    double moment = drag * bodyHeight;
    /// Moves `late` on towards `wanted` and gives what acts now
    const auto lagged = [&](double& late, double wanted) {
        late += (wanted - late) * follows;
        return wingResponse(wanted, late);
    };
    Vector3 up = axes_.up;
    if (aero.liftAcrossAir && air.speed > 1.0) {
        const Vector3 across = up + air.flow * (-dot(up, air.flow) / (air.speed * air.speed));
        if (const double size = length(across); size > 1e-6)
            up = across * (1.0 / size);
    }
    const auto press = [&](double force, double forwards) {
        down += force;
        addForce(up * -force, onFloor(forwards));
    };
    const bool onStraights = aero.flaps && aero.flaps->onStraights;
    for (std::size_t i = 0; i < wings_.size(); i++) {
        const WingData& data = aero.wings[i];
        const Wing& wing = wings_[i];
        const double height = data.height == WingData::Height::Front  ? out.frontHeight
                              : data.height == WingData::Height::Rear ? out.rearHeight
                                                                      : middle;
        const bool isFloor = data.place == WingData::Place::Floor;
        const double angle = isFloor ? air.rake : data.angle + (air.rake - staticRake_);
        double lift = wing.lift.at(angle) * wing.liftForHeight.at(height);
        double wingDrag = wing.drag.at(angle) * wing.dragForHeight.at(height);
        if (isFloor)
            lift *= floorShare;
        if (wing.liftForYaw)
            lift *= wing.liftForYaw->at(out.yaw);
        if (wing.dragForYaw)
            wingDrag *= wing.dragForYaw->at(out.yaw);
        if (data.open && (onStraights ? !flapRules.lowGrip || data.place != WingData::Place::Rear
                                      : data.place != WingData::Place::Front)) {
            lift *= 1.0 + (data.open->lift - 1.0) * state_.flaps.open;
            wingDrag *= 1.0 + (data.open->drag - 1.0) * state_.flaps.open;
        }
        const double share = data.place == WingData::Place::Front  ? air.front
                             : data.place == WingData::Place::Rear ? air.rear
                                                                   : 0.5 * (air.front + air.rear);
        const double force = air.pressure * lagged(out.wings[i], lift * data.area * share);
        const double part = wingDrag * data.area * air.drag;
        drag += part;
        moment += part * data.dragHeight.value_or(bodyHeight);
        frontDown += force * ((data.forwards + toRear_) / wheelbase);
        press(force, data.forwards);
    }
    const double frontBody = air.pressure * lagged(out.frontBody, aero.frontLift + open.front);
    const double rearBody = air.pressure * lagged(out.rearBody, aero.rearLift + open.rear);
    frontDown += frontBody;
    press(frontBody, toFront_);
    press(rearBody, -toRear_);

    const double dragArea = lagged(out.lateDrag, drag);
    const double dragForce = 0.5 * surroundings.airDensity * air.speed * air.speed * dragArea;
    const double acting = lagged(out.lateDragMoment, moment);
    out.lagging = true;
    dragAlong(air.flow, air.speed, dragForce, byParts && dragArea > 1e-6 ? acting / dragArea : bodyHeight);
    pushFromSide(air.flow);
    out.downforce = down;
    out.frontDownforce = frontDown;
    out.drag = dragForce;
}

/// All of the car's lift and drag from its map, with what its wings' angles add
void Vehicle::pushByMap(double time, const Air& air, const AeroMap& map) {
    const AeroData& aero = car_.aero;
    AirForces& out = state_.air;
    const double roll = air.roll * kDegrees;
    const auto& [forRoll, forYaw] = *mapLeans_;
    const AeroMap::Reading at = map.at(out.frontHeight, out.rearHeight);
    const double lift = map.lift * (at.lift * forRoll.lift.at(roll) * forYaw.lift.at(air.yaw));
    const double balance = clamp(at.balance + forRoll.balance.at(roll) + forYaw.balance.at(air.yaw), 0.0, 1.0);
    const Opened open = opened();
    // The rear wing's flap alone, with its share of the drag that both take off
    const double flap = state_.flaps.open;
    const double both = std::abs(map.open.front) + std::abs(map.open.rear);
    const double flapDrag = both > 0.0 ? (map.open.drag * std::abs(map.open.rear)) / both : map.open.drag;
    double drag =
        map.drag * (at.drag * forRoll.drag.at(roll) * forYaw.drag.at(air.yaw)) + flapDrag * flap + open.drag;
    double front = air.pressure * (lift * balance + open.front);
    double rear = air.pressure * (lift * (1.0 - balance) + map.open.rear * flap + open.rear);
    for (std::size_t i = 0; i < wings_.size(); i++) {
        const WingData& data = aero.wings[i];
        const double angle = data.angle + (air.rake - staticRake_);
        const double force = air.pressure * wings_[i].lift.at(angle) * data.area;
        const double share = clamp((data.forwards + toRear_) / car_.chassis.wheelbase, 0.0, 1.0);
        front += force * share;
        rear += force * (1.0 - share);
        drag += wings_[i].drag.at(angle) * data.area;
    }
    const auto follow = [&](double& force, double wanted, double delay) {
        force += (wanted - force) * (delay > 0.0 ? js::min(1.0, time / delay) : 1.0);
    };
    follow(out.frontDownforce, front * air.front, map.frontDelay);
    follow(out.rearDownforce, rear * air.rear, map.rearDelay);
    follow(out.drag, 0.5 * surroundings.airDensity * air.speed * air.speed * drag * air.drag, map.dragDelay);
    out.downforce = out.frontDownforce + out.rearDownforce;

    addForce(axes_.up * -out.frontDownforce, onFloor(toFront_));
    addForce(axes_.up * -out.rearDownforce, onFloor(-toRear_));
    dragAlong(air.flow, air.speed, out.drag, aero.dragHeight.value_or(0.0));
    pushFromSide(air.flow);
}

/// @param force against the car's way through the air
void Vehicle::dragAlong(const Vector3& air, double speed, double force, double height) {
    if (speed > 1e-3)
        addForce(air * -(force / speed), rotated({0.0, height, 0.0}, state_.orientation) + state_.position);
}

void Vehicle::pushFromSide(const Vector3& air) {
    const double sideways = sidePush(sideAir_, {.speed = air,
                                                .turning = state_.turning,
                                                .left = axes_.left,
                                                .up = axes_.up,
                                                .forward = axes_.forward,
                                                .density = surroundings.airDensity});
    if (sideways != 0.0)
        addForce(axes_.left * sideways,
                 rotated({0.0, sideAir_.up, sideAir_.forwards}, state_.orientation) + state_.position);
}

} // namespace lcd
