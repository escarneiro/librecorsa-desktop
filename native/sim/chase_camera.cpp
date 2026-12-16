#include "sim/chase_camera.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace lcd {

namespace {

constexpr double kPerDegree = std::numbers::pi / 180.0;
constexpr double kDistance = 3.0;
constexpr double kHeight = 1.24;
constexpr double kPitch = -4.0 * kPerDegree;
constexpr double kFieldOfViewDeg = 60.0;
/// Added at 350 km/h
constexpr double kSpeedFieldOfViewDeg = 8.0;
/// Slower changes of the vertical G than this (1.2 Hz) don't move the camera
constexpr double kLiftTime = 1.0 / (2.0 * std::numbers::pi * 1.2);
constexpr double kMostHeave = 0.18;
/// The most it trails the nose, so that a spin takes it round
constexpr double kMostLag = 0.35;
constexpr double kFullRoll = 0.785;
constexpr Vector3 kUp{0.0, 1.0, 0.0};

/// How much of the way to go in `h` seconds, for a share of it in each 1/60 s
double blend(double perSixtieth, double h) {
    return 1.0 - js::pow(1.0 - js::min(1.0, perSixtieth), h * 60.0);
}

double smootherStep(double x) {
    const double r = std::clamp(x, 0.0, 1.0);
    return r * r * r * (r * (r * 6.0 - 15.0) + 10.0);
}

double lengthSquared(const Vector3& v) {
    return v.x * v.x + v.y * v.y + v.z * v.z;
}

/// `v` without its height, 1 long; `otherwise` if nothing is left
Vector3 levelled(const Vector3& v, const Vector3& otherwise) {
    const Vector3 flat{v.x, 0.0, v.z};
    return lengthSquared(flat) > 1e-8 ? normalized(flat) : otherwise;
}

Vector3 acrossOr(const Vector3& a, const Vector3& b, const Vector3& otherwise) {
    const Vector3 across = cross(a, b);
    return lengthSquared(across) > 1e-8 ? normalized(across) : otherwise;
}

} // namespace

void ChaseCamera::start(const CarPose& car, const Vector3& forward, const Vector3& levelForward) {
    velocity_ = car.velocity;
    speed_ = length(car.velocity);
    pitch_ = js::asin(std::clamp(forward.y, -1.0, 1.0));
    direction_ = levelForward;
    fieldOfViewDeg_ = kFieldOfViewDeg;
    lastLift_ = car.verticalG - 1.0;
    lift_ = 0.0;
    load_ = {};
    shake_ = {};
    roll_ = 0.0;
    started_ = true;
}

ChaseCamera::View ChaseCamera::update(double seconds, const CarPose& car, const CarShape& shape) {
    const double h = seconds > 0.0 ? std::min(seconds, 0.05) : 0.0;
    const double speed = length(car.velocity);

    // Further than the car could have driven
    if (distance(lastPosition_, car.position) > js::max(5.0, seconds > 0.0 ? 2.0 * speed * seconds : 0.0))
        started_ = false;
    lastPosition_ = car.position;

    const Vector3 right = rotated({-1.0, 0.0, 0.0}, car.orientation);
    const Vector3 up = rotated(kUp, car.orientation);
    const Vector3 forward = rotated({0.0, 0.0, 1.0}, car.orientation);
    const Vector3 levelForward = levelled(forward, {0.0, 0.0, 1.0});
    const Vector3 levelRight = levelled(right, {-levelForward.z, 0.0, levelForward.x});

    if (!started_)
        start(car, forward, levelForward);
    if (h > 0.0) {
        const double lift = car.verticalG - 1.0;
        lift_ = kLiftTime / (kLiftTime + h) * (lift_ + lift - lastLift_);
        lastLift_ = lift;
        const Vector3 force{car.lateralG, lift_, car.longitudinalG};
        load_ = lerp(load_, force, blend(2.0 / 60.0, h));
        shake_ = lerp(shake_, force, blend(30.0 / 60.0, h));
        velocity_ = lerp(velocity_, car.velocity, blend(8.0 / 60.0, h));
        speed_ += (speed - speed_) * blend(32.0 / 60.0, h);
    }

    // Looks up and down with the car's way; at a crawl, with its nose
    const double moving = std::clamp(speed_ - 1.0, 0.0, 1.0);
    const double nose = js::asin(std::clamp(forward.y, -1.0, 1.0));
    const double smoothSpeed = length(velocity_);
    const double climb = smoothSpeed > 1e-5 ? velocity_.y / smoothSpeed : forward.y;
    const double wantedPitch = nose + (js::asin(std::clamp(climb, -1.0, 1.0)) - nose) * moving;
    pitch_ += (wantedPitch - pitch_) * blend(2.0 / 60.0, h);

    const double pull = js::max(1.0, speed);
    Vector3 way{velocity_.x, 0.0, velocity_.z};
    if (lengthSquared(way) < 1e-6)
        way = levelForward * pull;
    const Vector3 wanted = lerp(levelForward * pull, way, moving);
    direction_ = levelled(lerp(direction_, wanted, blend(1.0 / 60.0, h)), levelForward);
    const double lag = js::atan2(cross(levelForward, direction_).y, dot(direction_, levelForward));
    if (std::abs(lag) > kMostLag)
        direction_ = normalized(rotated(levelForward, kUp, js::sign(lag) * kMostLag));

    // Its own directions, leaning forward and back with the car but not to the sides
    Vector3 cameraUp = up + levelRight * -dot(up, levelRight);
    if (lengthSquared(cameraUp) < 1e-8)
        cameraUp = kUp;
    Vector3 cameraRight = acrossOr(direction_, cameraUp, levelRight);
    Vector3 looking = normalized(rotated(direction_, cameraRight, pitch_));
    cameraRight = acrossOr(looking, cameraUp, levelRight);

    const double halfWheelbase = shape.wheelbase * 0.5;
    const double boom = kDistance + halfWheelbase + (js::sin(js::atan(1.5 * load_.z - 0.258)) + 0.25) * 0.35;
    const double height = kHeight + boom * js::tan(-kPitch);
    const double heave =
        std::clamp(js::sin(js::atan(-load_.y)) * 0.32 + js::sin(js::atan(-shake_.y)) * 0.08 * (speed_ / 30.0),
                   -kMostHeave, kMostHeave);

    // Higher on banking, where the road would hide the car
    const double lean = -js::atan2(dot(cross(right, levelRight), forward), dot(right, levelRight));
    const double banked = smootherStep(std::clamp(std::abs(lean), 0.0, kFullRoll) / kFullRoll);
    roll_ += (height * 0.65 * js::tan(banked * kFullRoll) - roll_) * blend(1.0 / 60.0, h);
    const double sway = -js::sin(js::atan(load_.x)) * (shape.wheelbase / 8.0);

    View out;
    out.position = car.position + looking * -boom + cameraUp * (height + shape.gravityHeight) +
                   up * (roll_ + heave) + right * sway;
    const double heavePitch = -js::atan(heave / js::max(0.5, boom + halfWheelbase));
    looking = normalized(rotated(looking, cameraRight, heavePitch + kPitch));
    out.lookAt = out.position + looking * 15.0;

    // About one degree of tilt in corners, and some of the banking's
    out.up = rotated(kUp, levelForward, -kPerDegree * js::sin(js::atan(2.0 * load_.x)));
    if (banked > 1e-4)
        out.up = lerp(out.up, up, banked * 0.35);
    out.up = normalized(out.up);

    const double fast = std::clamp(speed_ * 3.6 / 350.0, 0.0, 1.0);
    fieldOfViewDeg_ +=
        (kFieldOfViewDeg + fast * kSpeedFieldOfViewDeg - fieldOfViewDeg_) * blend(10.0 / 60.0, h);
    out.fieldOfViewDeg = fieldOfViewDeg_;
    return out;
}

} // namespace lcd
