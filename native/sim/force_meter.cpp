#include "sim/force_meter.hpp"

#include "core/jsmath.hpp"
#include "sim/ffb_shaper.hpp"

#include <algorithm>
#include <cmath>

namespace lcd {

void ForceMeter::add(double force, double shaped, double gain, double curve, double seconds, double now) {
    // As the strength scales it: before the knee and the curve
    const double straight = unapplyFfbKnee(shaped, gain);
    forces_[next_] = static_cast<float>(std::abs(unapplyFfbCurve(straight, curve)));
    next_ = (next_ + 1) % kMost;
    count_ = std::min(kMost, count_ + 1);
    if (now - suggestedAt_ >= 1000.0 && count_ >= 600 && gain > 0.0) {
        suggestedAt_ = now;
        suggest(gain);
    }
    reading_.force = force;
    // What the knee eased into full force counts too: the strength is too much for the wheel
    reading_.clips = std::abs(force) > 1.0 || std::abs(straight) > 1.0;
    reading_.peak = js::max(std::abs(force), reading_.peak * js::exp(-seconds / 1.5));
}

void ForceMeter::suggest(double gain) {
    // 0.01 each, the last for all from 2 up
    std::array<std::size_t, 201> bins{};
    for (std::size_t i = 0; i < count_; i++)
        bins[static_cast<std::size_t>(
            std::min(200.0, std::floor(static_cast<double>(forces_[i]) * 100.0)))]++;
    const auto rank = static_cast<std::size_t>(static_cast<double>(count_) * 0.98);
    std::size_t seen = 0;
    std::size_t bin = 0;
    while (bin < bins.size() - 1 && seen + bins[bin] <= rank)
        seen += bins[bin++];
    const double high = (static_cast<double>(bin) + 0.5) / 100.0;
    reading_.suggested.reset();
    if (high <= 0.02 || (high >= 0.55 && high <= 1.0))
        return;
    const double wanted = js::round(js::min(2.0, js::max(0.1, (gain * 0.9) / high)) * 20.0) / 20.0;
    if (std::abs(wanted - gain) >= 0.05)
        reading_.suggested = wanted;
}

void ForceMeter::forget() {
    next_ = 0;
    count_ = 0;
}

void ForceMeter::reset() {
    forget();
    reading_ = {};
}

} // namespace lcd
