#include "sim/camera_shake.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace lcd {

namespace {

constexpr double kTurn = 2.0 * std::numbers::pi;
constexpr double kPerDegree = std::numbers::pi / 180.0;

// Changes of the suspension slower than 2 Hz don't shake
constexpr double kQuickTime = 1.0 / (kTurn * 2.0);
constexpr double kForgetTime = 0.5;
// Of a usual car, in mm
constexpr double kWheelbase = 3400.0;
constexpr double kTrack = 1460.0;
/// A little more than the body turns, to be seen
constexpr double kTurnGain = 1.5;
constexpr double kHeavePerMm = 0.5e-3;
constexpr double kMostTurn = 0.6 * kPerDegree;
constexpr double kMostHeave = 0.004;
constexpr double kLongestStep = 0.05;

constexpr double kSpringRate = kTurn * 9.0;
constexpr double kSpringDamping = 0.35;

// At 120 km/h and over: the knock as a wheel gets on a kerb (rad/s and m/s), and the noise on it (rad/s²)
constexpr double kKerbSpeed = 120.0;
constexpr double kKnockRoll = 0.25;
constexpr double kKnockPitch = 0.1;
constexpr double kKnockHeave = 0.05;
constexpr double kKerbNoise = 4.0;

// The player's shake at its most
constexpr double kAirTurn = 0.35 * kPerDegree;
constexpr double kAirHeave = 0.003;
constexpr double kKerbTurn = 0.45 * kPerDegree;
constexpr double kAirSpeed = 340.0;
/// Of the road's shake, on top
constexpr double kMoreRoad = 1.5;

double within(double x, double most) {
    return std::clamp(x, -most, most);
}

double wave(double time, double hertz, double ahead) {
    return js::sin(time * 2.0 * std::numbers::pi * hertz + ahead);
}

CameraPlace turned(const Vector3& position, const Vector3& looking, const Vector3& up, double pitch,
                   double roll) {
    const Vector3 right = cross(looking, up);
    // It leans about the way it looks, and that then goes up or down about its right
    const Vector3 leant = up * js::cos(roll) + right * -js::sin(roll);
    const Quaternion nod = aroundAxis(right, pitch);
    return {position, rotated(looking, nod), rotated(leant, nod)};
}

} // namespace

void RoadShake::Spring::step(double target, double seconds) {
    speed +=
        (kSpringRate * kSpringRate * (target - at) - 2.0 * kSpringDamping * kSpringRate * speed) * seconds;
    at += speed * seconds;
}

void RoadShake::Spring::keepWithin(double most) {
    if (std::abs(at) <= most)
        return;
    at = js::sign(at) * most;
    speed = 0.0;
}

Shake RoadShake::update(double seconds, const std::array<double, kWheels>& travels, const KerbSides& kerbs,
                        double kmh) {
    const double h = seconds > 0.0 ? std::min(seconds, kLongestStep) : 0.0;
    const auto now = [&] { return Shake{pitch_.at, roll_.at, heave_.at}; };
    if (!started_) {
        travels_ = travels;
        speeds_ = {};
        quick_ = {};
        moved_ = {};
        kerbs_ = kerbs;
        started_ = true;
        return now();
    }
    if (h <= 0.0)
        return now();

    const double kept = kQuickTime / (kQuickTime + h);
    const double remembered = js::exp(-h / kForgetTime);
    for (std::size_t i = 0; i < kWheels; i++) {
        const double speed = (travels[i] - travels_[i]) / h;
        quick_[i] = kept * (quick_[i] + speed - speeds_[i]);
        speeds_[i] = speed;
        travels_[i] = travels[i];
        moved_[i] = moved_[i] * remembered + quick_[i] * h;
    }

    const double front = (moved_[kLeftFront] + moved_[kRightFront]) * 0.5;
    const double rear = (moved_[kLeftRear] + moved_[kRightRear]) * 0.5;
    const double left = (moved_[kLeftFront] + moved_[kLeftRear]) * 0.5;
    const double right = (moved_[kRightFront] + moved_[kRightRear]) * 0.5;
    const double mean =
        (moved_[kLeftFront] + moved_[kRightFront] + moved_[kLeftRear] + moved_[kRightRear]) * 0.25;
    const double toPitch = within((front - rear) / kWheelbase * kTurnGain, kMostTurn * 2.0);
    const double toRoll = within((right - left) / kTrack * kTurnGain, kMostTurn * 2.0);
    const double toHeave = within(-mean * kHeavePerMm, kMostHeave * 2.0);

    const double fast = std::clamp(kmh / kKerbSpeed, 0.0, 1.0);
    const auto knock = [&](double side) {
        roll_.speed += side * kKnockRoll * fast;
        pitch_.speed += kKnockPitch * fast;
        heave_.speed += kKnockHeave * fast;
    };
    if (kerbs.left && !kerbs_.left)
        knock(-1.0);
    if (kerbs.right && !kerbs_.right)
        knock(1.0);
    kerbs_ = kerbs;
    if (kerbs.any()) {
        const double rattle = noise() * kKerbNoise * fast * h;
        roll_.speed += kerbs.left ? -rattle : rattle;
        pitch_.speed += noise() * kKerbNoise * 0.5 * fast * h;
    }

    for (int half = 0; half < 2; half++) {
        pitch_.step(toPitch, h * 0.5);
        roll_.step(toRoll, h * 0.5);
        heave_.step(toHeave, h * 0.5);
    }
    pitch_.keepWithin(kMostTurn);
    roll_.keepWithin(kMostTurn);
    heave_.keepWithin(kMostHeave);
    return now();
}

void RoadShake::reset() {
    started_ = false;
    pitch_ = {};
    roll_ = {};
    heave_ = {};
}

double RoadShake::noise() {
    seed_ = seed_ * 1664525U + 1013904223U;
    return static_cast<double>(seed_) / 2147483648.0 - 1.0;
}

Shake airShake(double time, double kmh, bool onKerb, double amount) {
    if (!(amount > 0.0))
        return {};
    const double fast = js::min(1.0, js::max(0.0, std::abs(kmh) / kAirSpeed));
    const double air = fast * fast * amount;
    const double kerb = onKerb ? js::min(1.0, std::abs(kmh) / kKerbSpeed) * amount : 0.0;
    const double a = wave(time, 12.7, 0.0) * 0.6 + wave(time, 19.3, 1.3) * 0.4;
    const double b = wave(time, 15.1, 2.1) * 0.55 + wave(time, 23.9, 0.4) * 0.45;
    const double c = wave(time, 17.7, 0.9) * 0.6 + wave(time, 21.1, 2.6) * 0.4;
    return {.pitch = a * (air * kAirTurn + kerb * kKerbTurn * 0.5),
            .roll = b * (air * kAirTurn * 0.7 + kerb * kKerbTurn),
            .heave = c * (air + kerb * 0.6) * kAirHeave};
}

Shake onCarShake(const Shake& road, const Shake& air, bool still, double amount) {
    return road * ((still ? 0.0 : 1.0) + js::max(0.0, amount) * kMoreRoad) + air;
}

double kerbLift(double time) {
    return js::sin(time * 95.0) * 0.018;
}

CameraPlace cameraOnCar(const Vector3& at, double pitch, const CarPose& car, const Shake& shake) {
    const Vector3 up = rotated({0.0, 1.0, 0.0}, car.orientation);
    return turned(car.position + rotated(at, car.orientation) + up * shake.heave,
                  rotated({0.0, 0.0, 1.0}, car.orientation), up, pitch + shake.pitch, shake.roll);
}

CameraPlace shaken(const Vector3& position, const Vector3& lookAt, const Vector3& up, const Vector3& carUp,
                   const Shake& shake) {
    const Vector3 looking = normalized(lookAt - position);
    const Vector3 right = normalized(cross(looking, up));
    return turned(position + carUp * shake.heave, looking, cross(right, looking), shake.pitch, shake.roll);
}

} // namespace lcd
