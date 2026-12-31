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
                                          const CameraFeelNow& feel, const Head& head) {
    time_ += seconds;
    const Shake bumps = roadShake_.update(seconds, road.travels, road.kerbs, road.kmh);
    const Shake air = airShake(time_, road.kmh, road.kerbs.any(), feel.shake);
    const bool atHead = traitsOf(view).atHead;
    const bool freeHead = atHead && head.free && head.driving;
    const HeadPose neck = neck_.update(seconds, car, freeHead ? &head.load : nullptr);
    if (!freeHead || !head.helmet)
        helmet_.reset();
    LookAngles look;
    if (traitsOf(view).inCabin)
        look = looking_.update(seconds, head.look);
    else
        looking_.reset();
    if (eye != nullptr) {
        const Shake shake = onCarShake(bumps, air, atHead && !head.free, feel.shake);
        CameraPlace at = cameraOnCar(eye->position + Vector3{0.0, 0.0, shape.middle}, eye->pitch, car, shake);
        if (atHead)
            at = withHead(at, neck, car);
        if (freeHead && head.helmet)
            at = withHead(at, helmet_.update(seconds, car, head.load, *head.helmet, head.openCockpit), car);
        // Last, so it takes the neck and the helmet with it
        at = lookingAround(at, look, car);
        return {at, eye->fieldOfViewDeg + feel.widerDeg};
    }
    const Vector3 carUp = rotated({0.0, 1.0, 0.0}, car.orientation);
    if (view == DrivingView::Helicopter) {
        const HelicopterCamera::View from = helicopter_.update(seconds, car);
        return {shaken(from.position, from.lookAt, {0.0, 1.0, 0.0}, carUp, {}),
                HelicopterCamera::kFieldOfViewDeg};
    }
    if (view == DrivingView::Trackside && trackside_) {
        const TracksideCameras::View from = trackside_->update(seconds, car, road.s, road.kerbs.any());
        return {shaken(from.position, from.lookAt, {0.0, 1.0, 0.0}, carUp, {}), from.fieldOfViewDeg};
    }
    const ChaseCamera::View from =
        chase_.update(seconds, car, shape, chasePlace(view), road.kerbs.any() ? kerbLift(time_) : 0.0);
    return {shaken(from.position, from.lookAt, from.up, carUp, air), from.fieldOfViewDeg + feel.widerDeg};
}

void DrivingCamera::reset() {
    chase_.reset();
    helicopter_.reset();
    if (trackside_)
        trackside_->reset();
    roadShake_.reset();
    helmet_.reset();
    looking_.reset();
}

void DrivingCamera::setStations(TracksideStations stations) {
    trackside_ = TracksideCameras(std::move(stations));
}

} // namespace lcd
