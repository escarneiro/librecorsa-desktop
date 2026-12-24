#include "sim/helicopter_camera.hpp"

#include "sim/chase_camera.hpp"

#include <cmath>

namespace lcd {

namespace {

constexpr double kBehind = 28.0;
/// In the world, not from the car's heading
constexpr Vector3 kOver{14.0, 24.0, 14.0};
constexpr double kAhead = 14.0;
/// How fast it closes in on where it wants to be, and on what it looks at (1/s)
constexpr double kPlaceRate = 6.0 / (1.0 - 6.0 / 60.0);
constexpr double kLookRate = 12.0 / (1.0 - 12.0 / 60.0);

/// @param from, to the way of what it follows since the last time, taken as straight
Vector3 follow(const Vector3& now, const Vector3& from, const Vector3& to, double rate, double seconds) {
    if (!(seconds > 0.0))
        return now;
    const double left = js::exp(-rate * seconds);
    const double behind = (1.0 - left) / (rate * seconds);
    return to - (to - from) * behind - (from - now) * left;
}

} // namespace

HelicopterCamera::View HelicopterCamera::update(double seconds, const CarPose& car) {
    const Vector3 forward = rotated({0.0, 0.0, 1.0}, car.orientation);
    const View wanted{car.position + forward * -kBehind + kOver, car.position + forward * kAhead};
    if (!started_ || jumped(car_, car, seconds)) {
        now_ = {wanted.position, car.position};
        wanted_ = wanted;
        started_ = true;
    } else {
        now_.position = follow(now_.position, wanted_.position, wanted.position, kPlaceRate, seconds);
    }
    now_.lookAt = follow(now_.lookAt, wanted_.lookAt, wanted.lookAt, kLookRate, seconds);
    wanted_ = wanted;
    car_ = car.position;
    return now_;
}

} // namespace lcd
