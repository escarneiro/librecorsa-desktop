#include "sim/driver_head.hpp"

#include "core/jsmath.hpp"

#include <cmath>
#include <numbers>

namespace lcd {

namespace {

constexpr double kPerDegree = std::numbers::pi / 180.0;
constexpr double kTurn = 2.0 * std::numbers::pi;

struct CarAxes {
    Vector3 right;
    Vector3 up;
    Vector3 forward;

    explicit CarAxes(const CarPose& car)
        : right(rotated({-1.0, 0.0, 0.0}, car.orientation)), up(rotated({0.0, 1.0, 0.0}, car.orientation)),
          forward(rotated({0.0, 0.0, 1.0}, car.orientation)) {}
};

/// As `x` while it is small, never past `most`
double upTo(double x, double most) {
    return most * js::tanh(x / most);
}

double finiteOr(double x, double otherwise) {
    return std::isfinite(x) ? x : otherwise;
}

// The neck
/// Turns smaller than this aren't seen (rad)
constexpr double kNoTurn = 1e-4;

// The helmet camera's numbers are the web's HELMET_CAM, at strength 1
constexpr double kMostStrength = 1.5;
constexpr double kMostG = 6.0;
constexpr double kSmoothing = 0.04;
/// How the head answers a force: metres and degrees for each g and at most, and the neck as a spring
struct Answer {
    double metres;
    double mostMetres;
    double degrees;
    double mostDegrees;
    double hertz;
    double damping;
};
constexpr Answer kAlong{0.012, 0.06, 0.75, 4.5, 2.2, 0.55};
constexpr Answer kAcross{0.007, 0.045, 0.65, 4.0, 1.6, 0.7};
constexpr Answer kBump{0.008, 0.02, 0.3, 1.0, 4.0, 0.35};
/// Vertical forces that last longer than this are no bumps (s)
constexpr double kBumpTime = 0.35;
/// The springs' steps are no longer than this (s)
constexpr double kSpringStep = 1.0 / 240.0;

// The air in an open cockpit
constexpr double kBuffetKmh = 300.0;
constexpr double kMostBuffet = 1.5;
/// Pitch, yaw, roll (degrees) and height (m) at that speed
constexpr std::array<double, 4> kBuffet{0.22, 0.15, 0.12, 0.0012};
constexpr std::array<std::array<double, 3>, 4> kBuffetHertz{
    {{6.1, 11.3, 17.9}, {5.3, 9.7, 15.1}, {7.7, 13.1, 19.3}, {8.3, 12.7, 16.1}}};
constexpr std::array<double, 3> kBuffetWeights{0.5, 0.33, 0.17};
/// How fast its loudness wanders (s)
constexpr double kLoudnessTime = 0.5;

} // namespace

CameraPlace withHead(const CameraPlace& from, const HeadPose& head, const CarPose& car) {
    const CarAxes axes(car);
    CameraPlace out = from;
    out.position = out.position + axes.right * head.right + axes.up * head.up + axes.forward * head.forwards;
    const auto turn = [&out](const Vector3& axis, double angle) {
        if (angle == 0.0)
            return;
        const Quaternion by = aroundAxis(axis, angle);
        out.looking = rotated(out.looking, by);
        out.up = rotated(out.up, by);
    };
    turn(axes.up, head.yaw);
    turn(axes.right, head.pitch);
    turn(axes.forward, head.roll);
    return out;
}

void LookingHead::Axis::follow(double target, double seconds) {
    constexpr double kRate = 12.0;
    constexpr double kThere = 1e-5;
    constexpr double kFastest = 400.0 * (std::numbers::pi / 180.0);
    const double off = at - target;
    if (std::abs(off) < kThere && std::abs(speed) < kThere) {
        at = target;
        speed = 0.0;
        return;
    }
    // A critically damped spring
    const double b = speed + kRate * off;
    const double decay = js::exp(-kRate * seconds);
    double next = target + (off + b * seconds) * decay;
    double nextSpeed = (b - kRate * (off + b * seconds)) * decay;
    const double most = kFastest * seconds;
    if (next - at > most) {
        next = at + most;
        nextSpeed = js::min(nextSpeed, kFastest);
    } else if (at - next > most) {
        next = at - most;
        nextSpeed = js::max(nextSpeed, -kFastest);
    }
    at = next;
    speed = nextSpeed;
}

LookAngles LookingHead::update(double seconds, const LookAngles& target) {
    const double step = seconds > 0.0 ? js::min(seconds, 0.1) : 0.0;
    if (step > 0.0) {
        yaw_.follow(finiteOr(target.yaw, 0.0), step);
        pitch_.follow(finiteOr(target.pitch, 0.0), step);
    }
    return {yaw_.at, pitch_.at};
}

void LookingHead::reset() {
    yaw_ = {};
    pitch_ = {};
}

CameraPlace lookingAround(const CameraPlace& from, const LookAngles& look, const CarPose& car) {
    CameraPlace out = withHead(from, {.yaw = look.yaw}, car);
    if (look.pitch != 0.0) {
        const Quaternion by = aroundAxis(normalized(cross(out.looking, out.up)), look.pitch);
        out.looking = rotated(out.looking, by);
        out.up = rotated(out.up, by);
    }
    return out;
}

HeadPose Neck::update(double seconds, const CarPose& car, const HeadLoad* load) {
    const CarAxes axes(car);
    double yaw = 0.0;
    double pitch = 0.0;
    double roll = 0.0;
    if (load != nullptr) {
        const double speed = js::hypot(load->forwards, load->sideways);
        // Where the car goes in a slide
        const double sliding = speed > 3.0 ? load->sideways / js::max(3.0, speed) : 0.0;
        const double slide = js::min(std::abs(sliding) * 0.8, 1.0);
        followsRoad_ = slide > 0.2 ? js::max(0.0, followsRoad_ - 0.5 * seconds)
                                   : js::min(1.0, followsRoad_ + 0.25 * seconds);
        const double toSlide = clamp(js::max(slide - 0.2, 0.0) * js::sign(sliding) * 0.35, -0.14, 0.14);
        // The corner ahead, but not off the road or at walking pace
        const Vector3 way = load->ahead - car.position;
        const double far = length(way);
        double toCorner = 0.0;
        if (far > 1.0) {
            const double share = clamp((15.0 - std::abs(load->offMiddle)) / 7.0, 0.0, 1.0) *
                                 clamp(dot(way, axes.forward) / far, 0.0, 1.0) * followsRoad_ *
                                 clamp((speed - 4.0) / 12.0, 0.0, 1.0);
            toCorner = clamp(-(dot(way, axes.right) / far) * 0.22, -0.1, 0.1) * share;
        }
        yaw = clamp(toSlide + toCorner, -0.17, 0.17);
        // Against the body's quick turns, which the late idea of up doesn't have yet
        up_ = normalized(lerp(up_, axes.up, js::min(1.0, seconds * 2.5)));
        const Vector3 across = cross(axes.up, up_);
        const double level = dot(axes.up, up_);
        pitch = clamp(js::atan2(dot(across, axes.right), level) * 0.6, -0.06, 0.06);
        roll = clamp(js::atan2(dot(across, axes.forward), level) * 0.6, -0.08, 0.08);
    } else {
        followsRoad_ = 1.0;
        up_ = axes.up;
    }
    now_.yaw += (yaw - now_.yaw) * js::min(1.0, seconds * 3.0);
    now_.pitch += (pitch - now_.pitch) * js::min(1.0, seconds * 14.0);
    now_.roll += (roll - now_.roll) * js::min(1.0, seconds * 14.0);
    const auto seen = [](double angle) { return std::abs(angle) > kNoTurn ? angle : 0.0; };
    return {.pitch = seen(now_.pitch), .yaw = seen(now_.yaw), .roll = seen(now_.roll)};
}

HelmetCamera::HelmetCamera() {
    for (auto& axis : phases_)
        for (double& phase : axis)
            phase = (noise() + 1.0) * std::numbers::pi;
}

void HelmetCamera::Spring::step(double seconds, double target, double turnRate, double damping) {
    speed += (turnRate * turnRate * (target - at) - 2.0 * damping * turnRate * speed) * seconds;
    at += speed * seconds;
}

HeadPose HelmetCamera::update(double seconds, const CarPose& car, const HeadLoad& load, double strength,
                              bool openCockpit) {
    const double by = clamp(finiteOr(strength, 0.0), 0.0, kMostStrength);
    const double h = seconds > 0.0 ? js::min(seconds, 0.1) : 0.0;
    const double upG = clamp(finiteOr(load.upG, 1.0), -1.0, 5.0);
    if (!started_) {
        lastUpG_ = upG;
        started_ = true;
    }
    if (h > 0.0) {
        const double soon = 1.0 - js::exp(-h / kSmoothing);
        const auto felt = [](double g) { return clamp(finiteOr(g, 0.0), -kMostG, kMostG); };
        alongG_ += (felt(car.longitudinalG) - alongG_) * soon;
        acrossG_ += (felt(car.lateralG) - acrossG_) * soon;
        bumpG_ = kBumpTime / (kBumpTime + h) * (bumpG_ + upG - lastUpG_);
        lastUpG_ = upG;

        const double steps = std::ceil(h / kSpringStep);
        const double each = h / steps;
        for (int i = 0; i < static_cast<int>(steps); i++) {
            along_.step(each, alongG_, kTurn * kAlong.hertz, kAlong.damping);
            across_.step(each, acrossG_, kTurn * kAcross.hertz, kAcross.damping);
            bump_.step(each, bumpG_, kTurn * kBump.hertz, kBump.damping);
        }
        frame_ += (h - frame_) * (1.0 - js::exp(-h / 0.5));
    }

    // The head is late: braking throws it forwards and down, a corner outwards, a bump drops it
    const auto metres = [by](const Answer& a, double g) { return upTo(g * a.metres, a.mostMetres) * by; };
    const auto degrees = [](const Answer& a, double g) { return upTo(g * a.degrees, a.mostDegrees); };
    HeadPose out{.right = -metres(kAcross, across_.at),
                 .up = -metres(kBump, bump_.at),
                 .forwards = -metres(kAlong, along_.at),
                 .pitch = (degrees(kAlong, along_.at) - degrees(kBump, bump_.at)) * kPerDegree * by,
                 .roll = -degrees(kAcross, across_.at) * kPerDegree * by};
    if (openCockpit && by > 0.0)
        buffet(h, load.kmh, by, out);
    return out;
}

void HelmetCamera::buffet(double seconds, double kmh, double strength, HeadPose& pose) {
    const double speed = js::max(0.0, finiteOr(kmh, 0.0)) / kBuffetKmh;
    const double air = js::min(kMostBuffet, speed * speed);
    // Waves too quick for the frame rate would show as slow ones: they fade out
    const double quickest = 0.5 / js::max(1e-3, frame_);
    std::array<double, kAxes> moved{};
    for (std::size_t axis = 0; axis < kAxes; axis++) {
        if (seconds > 0.0) {
            const double was = loudness_[axis];
            loudness_[axis] = was - (was / kLoudnessTime) * seconds +
                              std::sqrt((2.0 * seconds) / kLoudnessTime) * noise() * 1.732;
        }
        const double loud = clamp(0.65 + 0.35 * loudness_[axis], 0.2, 1.2);
        double sum = 0.0;
        for (std::size_t i = 0; i < kWaves; i++) {
            const double hertz = kBuffetHertz[axis][i];
            double& phase = phases_[axis][i];
            if (seconds > 0.0)
                phase = std::fmod(phase + kTurn * hertz * seconds, kTurn);
            const double shown = clamp((0.8 * quickest - hertz) / (0.2 * quickest), 0.0, 1.0);
            sum += kBuffetWeights[i] * shown * js::sin(phase);
        }
        moved[axis] = sum * loud * air * strength * kBuffet[axis];
    }
    pose.pitch += moved[0] * kPerDegree;
    pose.yaw += moved[1] * kPerDegree;
    pose.roll += moved[2] * kPerDegree;
    pose.up += moved[3];
}

void HelmetCamera::reset() {
    along_ = {};
    across_ = {};
    bump_ = {};
    alongG_ = 0.0;
    acrossG_ = 0.0;
    bumpG_ = 0.0;
    lastUpG_ = 1.0;
    started_ = false;
    loudness_ = {};
}

double HelmetCamera::noise() {
    seed_ = seed_ * 1664525U + 1013904223U;
    return static_cast<double>(seed_) / 2147483648.0 - 1.0;
}

} // namespace lcd
