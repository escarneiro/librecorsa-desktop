#include "sim/cars_together.hpp"

#include "core/jsmath.hpp"
#include "sim/lap_ring.hpp"
#include "sim/vehicle_parts.hpp"

#include <cmath>
#include <optional>

namespace lcd {

namespace {

/// Touches closer together than this are one contact (s)
constexpr double kOneContact = 0.3;
/// Looked at no further when one car is so far above the other (m)
constexpr double kFarOver = 2.0;

GroundPoint onCar(const ContactBody& car, GroundPoint at) {
    const double x = at.x - car.at.x;
    const double z = at.z - car.at.z;
    return {x * car.forward.z - z * car.forward.x, x * car.forward.x + z * car.forward.z};
}

} // namespace

void CarsTogether::stirAir(std::span<DrivenCar* const> cars, std::span<const WakeCar> more) {
    stirring_.clear();
    for (const DrivenCar* car : cars)
        if (car != nullptr)
            stirring_.push_back({car->place().s, car->place().lateral, car->place().forwards});
    stirring_.insert(stirring_.end(), more.begin(), more.end());
    std::size_t i = 0;
    for (DrivenCar* car : cars) {
        if (car == nullptr)
            continue;
        car->setWake(wakeAt(stirring_[i], stirring_, track_.length()));
        i++;
    }
}

/// m/s to the right
double CarsTogether::across(double s, GroundPoint velocity) const {
    const Vector3 right = track_.sampleAt(s).binormal;
    return (velocity.x * right.x + velocity.z * right.z) / orElse(js::hypot(right.x, right.z), 1.0);
}

std::span<const CarTouch> CarsTogether::part(std::span<DrivenCar* const> cars, double now,
                                             const std::function<bool(std::size_t, std::size_t)>& may) {
    touches_.clear();
    for (std::size_t i = 0; i < cars.size(); i++) {
        for (std::size_t k = i + 1; cars[i] != nullptr && k < cars.size(); k++) {
            if (cars[k] == nullptr || (may && !may(i, k)))
                continue;
            DrivenCar& a = *cars[i];
            DrivenCar& b = *cars[k];
            const Vector3 between = b.place().position - a.place().position;
            const double reach = a.contactBox().reach() + b.contactBox().reach();
            if (between.x * between.x + between.z * between.z > reach * reach ||
                std::abs(between.y) > kFarOver)
                continue;
            const std::array<ContactBody, 2> bodies{a.contactBody(), b.contactBody()};
            const std::optional<CarContact> hit = contactOf(bodies[0], bodies[1]);
            if (!hit)
                continue;

            const auto [at, begun] = episodes_.try_emplace({i, k});
            Episode& episode = at->second;
            const double since = now - episode.lastAt;
            if (begun || !(since >= 0.0 && since <= kOneContact))
                episode.first = {.ahead = wrapHalf(b.place().s - a.place().s, track_.length()),
                                 .lateral = {a.place().lateral, b.place().lateral},
                                 .across = {across(a.place().s, bodies[0].velocity),
                                            across(b.place().s, bodies[1].velocity)}};
            episode.lastAt = now;

            CarTouch& touch = touches_.emplace_back();
            touch.cars = {i, k};
            touch.speed = hit->speed;
            touch.first = episode.first;
            for (std::size_t side = 0; side < 2; side++) {
                const ContactBody& body = bodies[side];
                const Shove shove = heldBack(hit->shoves[side], hit->speed);
                (side == 0 ? a : b).shove(shove);
                const GroundPoint where = onCar(body, hit->at);
                touch.sides[side] = {.left = where.x,
                                     .forward = where.z,
                                     .sideways = std::abs(shove.velocity.x * body.forward.z -
                                                          shove.velocity.z * body.forward.x),
                                     .turned = shove.turning};
            }
        }
    }
    return touches_;
}

} // namespace lcd
