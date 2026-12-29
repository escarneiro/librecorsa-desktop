#include "content/standing_car.hpp"

namespace lcd {

namespace {

/// Of a wheel whose tyre isn't known, and how far a car's weight presses one in (m)
constexpr double kUsualRadius = 0.33;
constexpr double kPressed = 0.006;
/// Over a wheel's place, to look for the ground from (m)
constexpr double kAbove = 1.0;
constexpr double kDown = 1000.0;

} // namespace

CarPose standingCar(const CarRig& rig, const CarWheels& wheels, const Vector3& at, const Quaternion& turn,
                    Ground& ground, double middle) {
    CarPose out;
    out.position = at;
    out.orientation = turn;
    const Quaternion back = inverted(turn);
    const TyreSeating::Wheels seated = rig.seatedWheels(wheels.tyres());
    for (std::size_t i = 0; i < kWheels; i++) {
        Vector3 hub = seated[i] ? seated[i]->centre
                                : Vector3{i % 2 == 0 ? 0.75 : -0.75, kUsualRadius, i < 2 ? 1.3 : -1.3};
        hub.z += middle;
        const double radius = wheels.tyres()[i] ? wheels.tyres()[i]->radius : kUsualRadius;
        Vector3 foot = at + rotated({hub.x, 0.0, hub.z}, turn);
        GroundHit hit;
        if (ground.at({foot.x, foot.z}, foot.y + kAbove, hit))
            foot.y = hit.height;
        TyreStand stand;
        stand.foot = rotated(foot - at, back);
        stand.hub = {hub.x, stand.foot.y + radius - kPressed, hub.z};
        stand.radius = radius;
        stand.pressed = kPressed;
        stand.onRoad = true;
        out.wheels[i].hubHeight = (rotated(stand.hub, turn) + at).y;
        out.wheels[i].road = foot.y;
        out.wheels[i].stand = stand;
    }
    return out;
}

CarPose outOfSight(CarPose car) {
    car.position.y -= kDown;
    for (WheelPose& wheel : car.wheels) {
        wheel.hubHeight -= kDown;
        if (wheel.road)
            *wheel.road -= kDown;
    }
    return car;
}

} // namespace lcd
