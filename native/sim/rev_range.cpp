#include "sim/rev_range.hpp"

#include "core/jsmath.hpp"

#include <cmath>

namespace lcd {

RevLedBand revLedBand(double i, double count) {
    if (i < count / 3.0)
        return RevLedBand::Green;
    if (i < (2.0 * count) / 3.0)
        return RevLedBand::Yellow;
    if (i < (13.0 * count) / 15.0)
        return RevLedBand::Red;
    return RevLedBand::Shift;
}

RevLeds revLeds(double rpm, const std::array<double, 2>& range, double count) {
    const double r = std::isfinite(rpm) ? rpm : 0.0;
    const auto [start, full] = range;
    return {js::max(0.0, js::min(count, js::round(((r - start) / (full - start)) * count))), r >= full};
}

} // namespace lcd
