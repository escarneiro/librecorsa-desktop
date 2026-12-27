#include "sim/puff_drift.hpp"

#include <algorithm>
#include <numbers>

namespace lcd {

namespace {

/// Of its speed that a puff loses (1/s)
constexpr double kDrag = 2.2;
/// How far apart they start (m), either way
constexpr double kApart = 0.22;
/// rad/s, both ways together
constexpr double kTurning = 1.2;
/// Of its life in which it comes up
constexpr double kComes = 0.12;

} // namespace

void PuffDrift::setMost(std::size_t most) {
    most_ = most;
    if (puffs_.size() > most_)
        puffs_.resize(most_);
}

void PuffDrift::add(const Puff& puff, const std::function<double()>& random) {
    if (most_ == 0)
        return;
    // One by one, in the web's order
    Flying f{puff.at, puff.speed, puff.starts, puff.ends, puff.life, 0.0, puff.alpha, 0.0, 0.0, puff.colour};
    f.at.x += (random() - 0.5) * kApart;
    f.at.z += (random() - 0.5) * kApart;
    f.starts *= 0.8 + 0.4 * random();
    f.ends *= 0.8 + 0.4 * random();
    f.turn = random() * std::numbers::pi * 2.0;
    f.turning = (random() - 0.5) * kTurning;
    if (puffs_.size() < most_)
        puffs_.push_back(f);
    else
        puffs_[next_++ % most_] = f;
}

void PuffDrift::advance(double seconds) {
    const double keeps = js::max(0.0, 1.0 - kDrag * seconds);
    seen_.clear();
    for (std::size_t i = 0; i < puffs_.size();) {
        Flying& p = puffs_[i];
        p.age += seconds;
        if (p.age >= p.life) {
            p = puffs_.back();
            puffs_.pop_back();
            continue;
        }
        const double t = p.age / p.life;
        p.at += p.speed * seconds;
        p.speed = p.speed * keeps;
        p.turn += p.turning * seconds;
        // Quickly at first, and then it drifts out
        const double spread = 1.0 - (1.0 - t) * (1.0 - t);
        SeenPuff& out = seen_.emplace_back();
        out.at = {static_cast<float>(p.at.x), static_cast<float>(p.at.y), static_cast<float>(p.at.z)};
        out.size = static_cast<float>(js::max(0.01, mix(p.starts, p.ends, spread)));
        std::ranges::transform(p.colour, out.colour.begin(), [](double c) { return static_cast<float>(c); });
        out.alpha = static_cast<float>(p.alpha * smoothStep(t, 0.0, kComes) * js::pow(1.0 - t, 1.5));
        out.turn = static_cast<float>(p.turn);
        i++;
    }
}

} // namespace lcd
