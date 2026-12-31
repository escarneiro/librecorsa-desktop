#include "app/heard_field.hpp"

#include <cmath>
#include <numbers>

namespace lcd {

namespace {

/// A touch lasts a step of the drive, which the sound could miss (s)
constexpr double kTouchLasts = 0.05;
/// The sound takes every wheel for this large, and one of another size would seem to slip (m)
constexpr double kNominalRadius = 0.34;

Vector3 wide(const Vec3& v) {
    return {v[0], v[1], v[2]};
}

} // namespace

const HeardCars& HeardField::hear(std::span<const std::optional<DriveThread::Other>> cars,
                                  const std::function<std::size_t(std::size_t)>& sound,
                                  std::optional<std::size_t> followed, const DriveState* player,
                                  const Listener& by, double now, bool drives) {
    listen(by);
    heard_.on = true;
    for (std::size_t i = 0; i < cars.size(); i++) {
        if (!cars[i] || followed == i)
            continue;
        const DriveState& car = *cars[i]->state;
        bool touched = false;
        if (drives) {
            const auto [mine, fresh] = touches_.try_emplace(i, car.touches, 0.0);
            // Fewer in another run
            if (car.touches > mine->second.seen)
                mine->second.until = now + kTouchLasts;
            mine->second.seen = car.touches;
            touched = now < mine->second.until;
        }
        add(static_cast<int>(i), car, cars[i]->pose, sound(i), touched);
    }
    if (player != nullptr)
        add(kPlayerId, *player, player->pose, 0, false);
    return heard_;
}

const HeardCars& HeardField::silence(const Listener& by) {
    listen(by);
    return heard_;
}

void HeardField::listen(const Listener& by) {
    heard_.count = 0;
    heard_.on = false;
    heard_.ears = wide(by.camera.position);
    heard_.right = wide(by.camera.axes.right);
    heard_.up = wide(by.camera.axes.up);
    heard_.back = wide(by.camera.axes.back);
    heard_.inside = by.inside;
    heard_.plain = by.plain;
}

void HeardField::add(int id, const DriveState& car, const CarPose& pose, std::size_t sound, bool touched) {
    if (heard_.count == HeardCars::kMost)
        return;
    HeardCar& out = heard_.cars[heard_.count++];
    out.id = id;
    out.sound = sound;
    out.position = pose.position;
    out.velocity = pose.velocity;
    out.orientation = pose.orientation;
    out.throttle = car.throttle;
    for (std::size_t i = 0; i < kWheels; i++)
        out.wheelRpms[i] = car.wheelSpeeds[i] *
                           (pose.wheels[i].stand ? pose.wheels[i].stand->radius : kNominalRadius) /
                           kNominalRadius * (30.0 / std::numbers::pi);
    out.rpm = std::round(car.engineRpm);
    out.gear = car.gear;
    out.touched = touched;
}

} // namespace lcd
