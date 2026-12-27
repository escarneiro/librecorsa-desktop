#include "sim/tyre_spray.hpp"

#include "core/jsmath.hpp"

#include <cmath>
#include <numbers>

namespace lcd {

namespace {

/// None below the first speed, and the most from the second (m/s)
constexpr double kStarts = 9.0;
constexpr double kFull = 45.0;
// Puffs in a second, at the most: behind the rear tyres, beside the front ones, and of the plume
constexpr double kRearRate = 80.0;
constexpr double kFrontRate = 12.0;
constexpr double kPlumeRate = 44.0;
/// Of the car's speed that the water goes on with: the air behind a car goes along with it
constexpr double kCarried = 0.7;
/// No more are made up for in one frame
constexpr double kMostDue = 4.0;
/// Less isn't worth it
constexpr double kLeast = 0.01;

float single(double v) {
    return static_cast<float>(v);
}

} // namespace

double sprayAmount(double speed, double wetness, double water) {
    if (!(speed > kStarts) || !(wetness > 0.12))
        return 0.0;
    const double fast = smoothStep(speed, kStarts, kFull);
    return fast * fast * smoothStep(wetness, 0.12, 0.6) * (0.55 + 0.45 * smoothStep(water, 0.15, 2.0));
}

void TyreSpray::set(const Amount& amount) {
    amount_ = amount;
    if (puffs_.size() > amount_.puffs)
        puffs_.resize(amount_.puffs);
}

void TyreSpray::clear() {
    puffs_.clear();
    seen_.clear();
    next_ = 0;
    due_ = {};
}

void TyreSpray::advance(double seconds, const Car* car, const Air& air) {
    if (car != nullptr)
        throwUp(seconds, *car, air.water, due_);
    drift(seconds, air);
}

void TyreSpray::throwUp(double seconds, const Car& car, double water, Due& due) {
    if (!(seconds > 0.0))
        return;
    const Vector3 velocity = car.ahead * car.speed;
    const double speed = std::sqrt(dot(velocity, velocity));
    const double wet = sprayAmount(speed, car.wetness, water);
    const double amount = wet * car.onRoad * amount_.rate;
    if (amount < kLeast) {
        due = {};
        return;
    }
    const double fast = smoothStep(speed, kStarts, kFull) * amount_.plume;
    // More water is more puffs, each a little thicker; and so are the fewer ones of a lower quality
    const double thick = (0.65 + 0.35 * wet) * js::min(1.35, 1.0 / std::sqrt(amount_.rate));
    const Vector3 ahead = car.ahead;
    const Vector3 right = normalized(cross(ahead, {0.0, 1.0, 0.0}));
    const double glowFades = speed * 0.45;
    // In the web's order of chances
    const auto any = [&] { return random_(); };

    due.rear = js::min(kMostDue, due.rear + seconds * kRearRate * amount);
    while (due.rear >= 1.0) {
        due.rear -= 1.0;
        const Vector3& tyre = car.tyres[any() < 0.5 ? 2 : 3];
        const double side = any() * 0.4 - 0.2;
        const double carried = kCarried * (0.85 + 0.25 * any());
        Puff p;
        p.at = {tyre.x - ahead.x * 0.45 + right.x * side, tyre.y + 0.2,
                tyre.z - ahead.z * 0.45 + right.z * side};
        p.speed.x = velocity.x * carried + right.x * (any() - 0.5) * 2.4;
        p.speed.y = 1.5 + 1.6 * any();
        p.speed.z = velocity.z * carried + right.z * (any() - 0.5) * 2.4;
        p.ground = tyre.y;
        p.life = 0.45 + 0.35 * any();
        p.starts = 0.4;
        p.ends = (1.6 + 0.8 * any()) * (0.7 + 0.5 * fast);
        p.alpha = 0.48 * thick;
        p.glow = car.lamps * 0.55;
        p.glowFades = glowFades;
        p.rises = -1.0;
        add(p);
    }

    due.front = js::min(kMostDue, due.front + seconds * kFrontRate * amount);
    while (due.front >= 1.0) {
        due.front -= 1.0;
        const std::size_t which = any() < 0.5 ? 0 : 1;
        const Vector3& tyre = car.tyres[which];
        const double outwards = which == 0 ? 1.8 : -1.8;
        Puff p;
        p.at = {tyre.x - ahead.x * 0.3, tyre.y + 0.08, tyre.z - ahead.z * 0.3};
        p.speed.x = velocity.x * kCarried + right.x * outwards;
        p.speed.y = 0.6 + 0.6 * any();
        p.speed.z = velocity.z * kCarried + right.z * outwards;
        p.ground = tyre.y;
        p.life = 0.25 + 0.15 * any();
        p.starts = 0.3;
        p.ends = 0.9 + 0.4 * any();
        p.alpha = 0.22 * thick;
        p.rises = -1.5;
        add(p);
    }

    due.plume = js::min(kMostDue, due.plume + seconds * kPlumeRate * amount);
    while (due.plume >= 1.0) {
        due.plume -= 1.0;
        const Vector3& a = car.tyres[2];
        const Vector3& b = car.tyres[3];
        const double behind = 0.7 + 0.5 * any();
        const double side = any() - 0.5;
        const double carried = kCarried * (0.95 + 0.25 * any());
        Puff p;
        p.ground = 0.5 * (a.y + b.y);
        p.at.x = 0.5 * (a.x + b.x) - ahead.x * behind + (b.x - a.x) * side * 0.8;
        p.at.y = p.ground + 0.35 + 0.3 * any();
        p.at.z = 0.5 * (a.z + b.z) - ahead.z * behind + (b.z - a.z) * side * 0.8;
        p.speed.x = velocity.x * carried + right.x * side * 1.6;
        p.speed.y = 1.1 + 1.2 * any();
        p.speed.z = velocity.z * carried + right.z * side * 1.6;
        p.life = 1.0 + 0.8 * any();
        p.starts = 0.9;
        p.ends = (3.2 + 1.8 * any()) * (0.6 + 0.6 * fast);
        p.alpha = 0.38 * thick;
        p.glow = car.lamps * 0.7;
        p.glowFades = glowFades;
        p.rises = 0.25;
        add(p);
    }
}

void TyreSpray::add(Puff puff) {
    puff.starts *= 0.85 + 0.3 * random_();
    puff.ends *= 0.85 + 0.3 * random_();
    puff.turn = random_() * std::numbers::pi * 2.0;
    puff.turning = (random_() - 0.5) * 1.4;
    if (puffs_.size() < amount_.puffs)
        puffs_.push_back(puff);
    else
        puffs_[next_++ % amount_.puffs] = puff;
}

void TyreSpray::drift(double seconds, const Air& air) {
    seen_.clear();
    const double step = clamp(seconds, 0.0, 0.1);
    const double slows = 1.0 - js::exp(-step * 2.0);
    const double settles = 1.0 - js::exp(-step * 3.0);
    for (std::size_t i = 0; i < puffs_.size();) {
        Puff& p = puffs_[i];
        p.age += step;
        if (p.age >= p.life) {
            p = puffs_.back();
            puffs_.pop_back();
            continue;
        }
        p.speed.x += (air.windX - p.speed.x) * slows;
        p.speed.z += (air.windZ - p.speed.z) * slows;
        p.speed.y += (p.rises - p.speed.y) * settles;
        p.at += p.speed * step;
        p.turn += p.turning * step;
        const double t = p.age / p.life;
        const double grown = 1.0 - (1.0 - t) * (1.0 - t);
        seen_.push_back(
            {.at = {single(p.at.x), single(p.at.y), single(p.at.z)},
             .size = single(p.starts + (p.ends - p.starts) * grown),
             .alpha = single(p.alpha * smoothStep(t, 0.0, 0.08) * (1.0 - smoothStep(t, 0.4, 1.0))),
             .turn = single(p.turn),
             .ground = single(p.ground),
             .glow = single(p.glow * js::exp(-p.age * p.glowFades))});
        i++;
    }
}

} // namespace lcd
