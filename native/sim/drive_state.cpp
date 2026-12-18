#include "sim/drive_state.hpp"

#include "core/jsmath.hpp"
#include "sim/vehicle_parts.hpp"

namespace lcd {

namespace {

constexpr Vector3 kUp{0.0, 1.0, 0.0};

} // namespace

DriveState stateOf(const DrivenCar& car) {
    const Vehicle& vehicle = car.vehicle();
    const VehicleState& from = vehicle.state();
    DriveState out;
    out.place = car.place();
    out.times = car.times();
    out.pose.position = out.place.position;
    out.pose.orientation = from.orientation;
    out.pose.velocity = from.velocity;
    for (std::size_t i = 0; i < kWheels; i++) {
        const VehicleWheel& wheel = from.wheels[i];
        out.pose.wheels[i] = {.hubHeight = wheel.hubHeight, .steer = wheel.steer, .spin = wheel.rotation};
        out.wheelSpeeds[i] = wheel.spin;
        out.slips[i] = {.load = js::round(wheel.load),
                        .angle = (wheel.slipAngle * kDegrees) / kDegrees,
                        .combined = wheel.slip,
                        .ratio = wheel.slipRatio,
                        .onRoad = true};
        out.travelSpeeds[i] = wheel.travelSpeed;
        out.surfaces[i] = wheel.ground.surface;
    }
    out.throttle = vehicle.lastInput().throttle;
    out.brake = vehicle.lastInput().brake;
    out.stalled = from.drive.stall.stalled;
    out.pose.steering = car.steering();
    out.pose.longitudinalG = from.longitudinalG;
    // The vehicle's is + to the left
    out.pose.lateralG = -from.lateralG;
    out.pose.verticalG = 1.0 + from.air.downforce / (vehicle.mass() * kGravity);
    out.gear = from.drive.gear;
    out.engineRpm = vehicle.engineRpm();
    out.fuel = car.fuel();
    out.traction = car.electronics().traction();
    out.brakes = car.electronics().brakes();
    out.aids = car.aids;
    out.autopilot = car.autopilotDrives;
    return out;
}

CarShape shapeOf(const CarData& car) {
    const ChassisData& chassis = car.chassis;
    const double front = chassis.wheelbase * (1.0 - chassis.frontWeight);
    const double rear = chassis.wheelbase - front;
    return {.wheelbase = chassis.wheelbase,
            .gravityHeight = chassis.gravityHeight,
            .middle = (front - rear) / 2.0};
}

CarPose carriedOn(const DriveState& state, double seconds) {
    CarPose out = state.pose;
    out.position = out.position + out.velocity * seconds;
    // Positive to the right, which is the other way about the car's own up
    out.orientation = out.orientation * aroundAxis(kUp, -state.place.turning * seconds);
    for (std::size_t i = 0; i < kWheels; i++) {
        out.wheels[i].hubHeight += out.velocity.y * seconds;
        out.wheels[i].spin += state.wheelSpeeds[i] * seconds;
    }
    return out;
}

} // namespace lcd
