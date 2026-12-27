#include "sim/title_camera.hpp"

#include <algorithm>
#include <cmath>

namespace lcd {

namespace {

// The web's BACKDROP.title
constexpr double kYaw = 0.8;
constexpr double kPitch = 0.13;
constexpr double kFieldOfViewDeg = 32.0;
/// Its slow turn, radians a second
constexpr double kSpin = 0.07;
/// How fast it moves to a new framing (1/s)
constexpr double kEase = 2.4;
/// Above the floor the camera stays under (m), and how far from the car it may go (the garage's hall)
constexpr double kRoofClear = 5.9;
constexpr double kHallReach = 15.5;
constexpr double kPi = 3.141592653589793;

double angleTo(double from, double to) {
    return std::atan2(std::sin(to - from), std::cos(to - from));
}

/// The distance that fits the car's length across most of its share of the screen's width
double fitDistance(double length, double aspect, double space, double fieldOfViewDeg) {
    const double tanHalf = std::tan(fieldOfViewDeg * kPi / 180.0 / 2.0);
    const double share = aspect < 1.0 ? 0.86 : std::clamp(space * 0.8, 0.2, 0.62);
    const double fitWidth = (length * 0.5 + 0.5) / (tanHalf * aspect * share);
    const double fitHeight = 1.4 / tanHalf;
    return std::max({fitWidth, fitHeight, length * 0.9 + 1.6});
}

} // namespace

void TitleCamera::frame(double frameX, double space) {
    frameX_ = frameX;
    space_ = space;
}

TitleCamera::View TitleCamera::update(double seconds, const CarPose& car, double wheelbase, double width,
                                      double height) {
    const double dt = std::clamp(seconds, 0.0, 0.1);
    const Vector3 forward = normalized(rotated({0.0, 0.0, 1.0}, car.orientation));
    const Vector3 up = normalized(rotated({0.0, 1.0, 0.0}, car.orientation));
    const Vector3 left = normalized(cross(up, forward));
    // Bodies run about 1.6 wheelbases nose to tail
    const double length = std::clamp(wheelbase * 1.62, 3.2, 6.2);
    const double aspect = width / std::max(1.0, height);
    const double k = 1.0 - std::exp(-kEase * dt);
    // Narrow windows put the car in the middle; the car slides over as the menu changes, at once the first time
    const double wantX = width >= 1024.0 || frameX_ < 0.0 ? frameX_ : 0.0;
    eased_ = placed_ ? eased_ + (wantX - eased_) * k : wantX;
    const double space = std::clamp(space_, 0.15, 1.0);

    spin_ += kSpin * dt;
    const double wantYaw = kYaw + spin_;
    const Vector3 target = car.position + up * 0.5;
    const double wantRadius = std::min(fitDistance(length, aspect, space, kFieldOfViewDeg), kHallReach);
    // Between the floor and the roof
    const double targetHeight = 0.5;
    const double lo = std::asin(std::clamp((0.22 - targetHeight) / wantRadius, -0.9, 0.9));
    const double hi = std::min(1.1, std::asin(std::clamp((kRoofClear - targetHeight) / wantRadius, -0.9, 0.99)));
    const double wantPitch = std::clamp(kPitch, lo, std::max(lo, hi));
    if (!placed_) {
        yaw_ = wantYaw;
        pitch_ = wantPitch;
        radius_ = wantRadius;
        aim_ = target;
        fieldOfViewDeg_ = kFieldOfViewDeg;
        placed_ = true;
    } else {
        fieldOfViewDeg_ += (kFieldOfViewDeg - fieldOfViewDeg_) * k;
        yaw_ += angleTo(yaw_, wantYaw) * k;
        pitch_ += (wantPitch - pitch_) * k;
        radius_ += (wantRadius - radius_) * k;
        aim_ = lerp(aim_, target, k);
    }
    const double level = std::cos(pitch_) * radius_;
    const Vector3 position = aim_ + forward * (std::cos(yaw_) * level) + left * (std::sin(yaw_) * level) +
                             up * (std::sin(pitch_) * radius_);
    return {position, aim_, up, fieldOfViewDeg_, eased_};
}

} // namespace lcd
