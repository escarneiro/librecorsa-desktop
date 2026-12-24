#include "sim/driving_camera.hpp"

namespace lcd {

namespace {

const ChasePlace& chasePlace(DrivingView view) {
    switch (view) {
    case DrivingView::ChaseClose:
        return kChaseClose;
    case DrivingView::ChaseFar:
        return kChaseFar;
    case DrivingView::ChaseLow:
        return kChaseLow;
    default:
        return kChaseUsual;
    }
}

} // namespace

DrivingCamera::View DrivingCamera::update(double seconds, DrivingView view, const CarEye* eye,
                                          const CarPose& car, const CarShape& shape, const Road& road,
                                          const CameraFeelNow& feel) {
    time_ += seconds;
    const Shake bumps = roadShake_.update(seconds, road.travels, road.kerbs, road.kmh);
    const Shake air = airShake(time_, road.kmh, road.kerbs.any(), feel.shake);
    if (eye != nullptr) {
        const Shake shake = onCarShake(bumps, air, traitsOf(view).atHead, feel.shake);
        return {cameraOnCar(eye->position + Vector3{0.0, 0.0, shape.middle}, eye->pitch, car, shake),
                eye->fieldOfViewDeg + feel.widerDeg};
    }
    const Vector3 carUp = rotated({0.0, 1.0, 0.0}, car.orientation);
    if (view == DrivingView::Helicopter) {
        const HelicopterCamera::View from = helicopter_.update(seconds, car);
        return {shaken(from.position, from.lookAt, {0.0, 1.0, 0.0}, carUp, {}),
                HelicopterCamera::kFieldOfViewDeg};
    }
    const ChaseCamera::View from =
        chase_.update(seconds, car, shape, chasePlace(view), road.kerbs.any() ? kerbLift(time_) : 0.0);
    return {shaken(from.position, from.lookAt, from.up, carUp, air), from.fieldOfViewDeg + feel.widerDeg};
}

void DrivingCamera::reset() {
    chase_.reset();
    helicopter_.reset();
    roadShake_.reset();
}

} // namespace lcd
