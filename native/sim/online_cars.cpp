#include "sim/online_cars.hpp"

#include "core/jsmath.hpp"
#include "sim/lap_ring.hpp"
#include "sim/online_contact.hpp"

#include <utility>

namespace lcd {

void OnlineCars::give(std::vector<OnlineCar> cars, double at) {
    cars_ = std::move(cars);
    at_ = at;
}

std::optional<double> OnlineCars::age(double now) const {
    const double age = now - at_;
    return age <= kGood ? std::optional(js::max(0.0, age)) : std::nullopt;
}

void OnlineCars::drive(DrivenCar& car, double now) {
    touches_.clear();
    if (steps_++ % kEvery != 0)
        return;
    const std::optional<double> since = age(now);
    if (cars_.empty() || !since) {
        if (std::exchange(stirred_, false))
            car.setWake({});
        return;
    }
    wakes_.clear();
    for (const OnlineCar& other : cars_) {
        wakes_.push_back(other.wake);
        wakes_.back().s = wrap(other.wake.s + other.wake.speed * *since, lapLength_);
    }
    const CarPlace& place = car.place();
    car.setWake(wakeAt({place.s, place.lateral, place.forwards}, wakes_, lapLength_));
    stirred_ = true;

    // How hard it hits, before any of them has pushed it
    const GroundPoint own = car.contactBody().velocity;
    for (const OnlineCar& other : cars_) {
        if (!other.solid)
            continue;
        ContactBody body = other.body;
        body.at.x += body.velocity.x * *since;
        body.at.z += body.velocity.z * *since;
        const std::optional<Shove> shove =
            shoveFrom(car.contactBody(), body, static_cast<double>(kEvery) * kVehicleStep);
        if (!shove)
            continue;
        car.shove(*shove);
        touches_.push_back({other.seen.id, js::hypot(own.x - body.velocity.x, own.z - body.velocity.z)});
    }
}

std::vector<ReplayCar> OnlineCars::seen(double now) const {
    std::vector<ReplayCar> out;
    const std::optional<double> since = age(now);
    if (!since)
        return out;
    for (const OnlineCar& car : cars_) {
        ReplayCar& there = out.emplace_back(car.seen);
        there.position.x += car.body.velocity.x * *since;
        there.position.z += car.body.velocity.z * *since;
        if (there.s)
            there.s = wrap(*there.s + car.wake.speed * *since, lapLength_);
    }
    return out;
}

} // namespace lcd
