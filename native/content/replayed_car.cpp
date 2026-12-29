#include "content/replayed_car.hpp"

#include "content/standing_car.hpp"
#include "core/jsmath.hpp"

#include <limits>

namespace lcd {

DriveState replayed(const ReplayCar& car, const Vector3& velocity, const DriveState& like,
                    const ReplayedModel& model, double rolled, double wheels, Ground& ground) {
    // As the web's sanitizeReplayTelemetry and applyReplayCarTelemetry leave a car's telemetry
    const double speed = js::max(0.0, car.speedKmh) / 3.6;
    DriveState out;
    out.times = like.times;
    if (car.lap)
        out.times.lap = *car.lap;
    out.times.outLap = car.outLap;
    out.fuel = like.fuel;
    out.aids = like.aids;
    out.steeringLock = like.steeringLock;
    out.tyres = like.tyres;
    out.tyreWindow = like.tyreWindow;
    out.weather = like.weather;
    out.wetness = like.wetness;
    out.air = like.air;
    out.road = like.road;
    out.compound = like.compound;
    out.steps = like.steps;

    out.pose = standingCar(model.rig, model.wheels, car.position, car.orientation, ground, model.middle);
    out.pose.velocity = velocity;
    out.pose.steering = car.steering;
    for (std::size_t i = 0; i < kWheels; i++) {
        WheelPose& wheel = out.pose.wheels[i];
        TyreStand& stand = *wheel.stand;
        wheel.steer = i < 2 ? -car.steering * model.lock : 0.0;
        wheel.spin = like.pose.wheels[i].spin + rolled / stand.radius;
        stand.spinSpeed = out.wheelSpeeds[i] = speed * wheels / stand.radius;
        out.wheelPlaces[i] = rotated(stand.hub, car.orientation) + car.position;
        // N, in whole ones
        out.slips[i] = {
            .load = i < 2 ? 3200.0 : 3800.0, .angle = 0.0, .combined = 0.0, .ratio = 0.0, .onRoad = true};
        out.surfaces[i] = Surface::Road;
    }
    out.place.s = car.s.value_or(like.place.s);
    out.place.forwards = speed;
    out.place.position = car.position;
    out.place.offTrack = car.offTrack;

    out.gear = car.gear;
    out.engineRpm = js::max(0.0, car.rpm);
    out.throttle = js::min(js::max(car.throttle, 0.0), 1.0);
    out.brake = js::min(js::max(car.brake, 0.0), 1.0);
    out.boostBar = 1.0 + out.throttle * 2.0;
    out.shaftSpeed = std::numeric_limits<double>::quiet_NaN();
    return out;
}

} // namespace lcd
