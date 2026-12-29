#include "sim/replay_view.hpp"

#include "core/jsmath.hpp"

#include <algorithm>
#include <cmath>

namespace lcd {

std::optional<ReplayView> replayView(std::span<const ReplayCar> cars, int car) {
    const auto it = std::ranges::find(cars, car, &ReplayCar::id);
    if (it == cars.end())
        return std::nullopt;
    const auto within = [](double value, double low, double high) {
        return std::isfinite(value) ? js::max(low, js::min(high, value)) : 0.0;
    };
    ReplayView out;
    if (it->distance) {
        out.position = 1;
        for (const ReplayCar& other : cars) {
            if (!other.distance)
                continue;
            out.of++;
            if (*other.distance > *it->distance)
                ++*out.position;
        }
    }
    out.speedKmh = std::isfinite(it->speedKmh) ? js::max(0.0, it->speedKmh) : 0.0;
    out.gear = it->gear;
    out.rpm = std::isfinite(it->rpm) ? js::max(0.0, it->rpm) : 0.0;
    out.throttle = within(it->throttle, 0.0, 1.0);
    out.brake = within(it->brake, 0.0, 1.0);
    out.steering = within(it->steering, -1.0, 1.0);
    out.pit = it->pit;
    out.offTrack = it->offTrack;
    return out;
}

} // namespace lcd
