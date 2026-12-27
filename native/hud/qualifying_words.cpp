#include "hud/qualifying_words.hpp"

#include "core/jsmath.hpp"
#include "hud/hud_format.hpp"

#include <cmath>
#include <cstddef>
#include <format>

namespace lcd::hud {

QualifyingLine qualifyingLine(const QualifyingReading& now) {
    const int left = static_cast<int>(js::max(0.0, std::ceil(now.left)));
    return {.line = now.lastLap ? (now.counts ? "Finish it" : "Lap deleted")
                                : std::format("{}:{:02}", left / 60, left % 60),
            .best = formatLapTime(now.best)};
}

std::vector<std::string> qualifierLaps(std::span<const std::optional<double>> laps) {
    std::vector<std::string> out;
    for (std::size_t i = 0; i < laps.size(); i++)
        out.push_back(!laps[i]              ? "No time"
                      : i == 0 || !laps[0] ? formatLapTime(laps[i])
                                           : std::format("+{:.3f}", (*laps[i] - *laps[0]) / 1000.0));
    return out;
}

} // namespace lcd::hud
