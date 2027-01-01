#include "sim/free_camera.hpp"

#include <cmath>
#include <numbers>

namespace lcd {

namespace {

constexpr double kMostPitch = (85.0 * std::numbers::pi) / 180.0;
constexpr double kSlowest = 2.0;
constexpr double kFastest = 140.0;
constexpr double kNarrowest = 18.0;
constexpr double kWidest = 95.0;
constexpr double kUsualFieldOfView = 55.0;
/// It gets to its speed in about this long (s)
constexpr double kEase = 0.055;
constexpr double kFastTimes = 3.0;
constexpr double kSlowTimes = 0.25;
constexpr double kLongestStep = 0.1;
constexpr Vector3 kUp{0.0, 1.0, 0.0};

} // namespace

void FreeCamera::reset() {
    started_ = false;
    velocity_ = {};
}

void FreeCamera::startBeside(const CarPose& car) {
    Vector3 forward = rotated({0.0, 0.0, 1.0}, car.orientation);
    forward.y = 0.0;
    forward = lengthSquared(forward) > 1e-6 ? normalized(forward) : Vector3{0.0, 0.0, 1.0};
    const Vector3 right = normalized(cross(forward, kUp));
    position_ = car.position + forward * -6.0 + right * 3.2 + kUp * 2.6;
    velocity_ = {};
    fieldOfViewDeg_ = kUsualFieldOfView;
    // At the car: never at its own place, which is metres away
    const Vector3 way{car.position.x - position_.x, car.position.y + 0.65 - position_.y,
                      car.position.z - position_.z};
    const Vector3 looking = way / length(way);
    yaw_ = js::atan2(-looking.x, -looking.z);
    pitch_ = clamp(js::asin(clamp(looking.y, -1.0, 1.0)), -kMostPitch, kMostPitch);
    started_ = true;
}

void FreeCamera::look(double yaw, double pitch) {
    yaw_ += yaw;
    pitch_ = clamp(pitch_ + pitch, -kMostPitch, kMostPitch);
}

void FreeCamera::changeSpeed(double times) {
    speed_ = clamp(speed_ * times, kSlowest, kFastest);
}

void FreeCamera::changeFieldOfView(double degrees) {
    fieldOfViewDeg_ = clamp(fieldOfViewDeg_ + degrees, kNarrowest, kWidest);
}

FreeCamera::View FreeCamera::update(double seconds, const CarPose& car, const Stick& stick,
                                    std::optional<double> lowest) {
    if (!started_)
        startBeside(car);
    const double h = seconds > 0.0 ? js::min(seconds, kLongestStep) : 0.0;
    if (h > 0.0) {
        look(stick.yaw * h, stick.pitch * h);
        const Quaternion turn = fromAngles(pitch_, yaw_, 0.0);
        Vector3 wanted = rotated({0.0, 0.0, -1.0}, turn) * stick.forwards +
                         rotated({1.0, 0.0, 0.0}, turn) * stick.right + kUp * stick.up;
        if (lengthSquared(wanted) > 1.0)
            wanted = normalized(wanted);
        wanted = wanted * (speed_ * (stick.fast ? kFastTimes : stick.slow ? kSlowTimes : 1.0));
        velocity_ = lerp(velocity_, wanted, 1.0 - js::exp(-h / kEase));
        position_ += velocity_ * h;
    }
    if (lowest && position_.y < *lowest) {
        position_.y = *lowest;
        velocity_.y = js::max(velocity_.y, 0.0);
    }
    return {position_, fromAngles(pitch_, yaw_, 0.0), fieldOfViewDeg_};
}

} // namespace lcd
