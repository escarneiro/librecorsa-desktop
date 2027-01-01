#include "sim/car_data.hpp"

#include "core/jsmath.hpp"

#include <cstddef>

namespace lcd {

double TurboData::steadyBoost(double rpm) const {
    return js::min(most, most * js::pow(js::max(0.0, rpm / referenceRpm), gamma));
}

double TurboData::askedBoost(double rpm, double plate) const {
    if (!throttleInLaw)
        return steadyBoost(rpm) * plate;
    return most * js::pow(js::min(1.0, js::max(0.0, (plate * rpm) / referenceRpm)), gamma);
}

namespace {

/// Between two of the rising `heights`
struct Between {
    std::size_t low = 0;
    std::size_t high = 0;
    /// Of the way from one to the other
    double share = 0.0;
};

Between between(const std::vector<double>& heights, double height) {
    const std::size_t last = heights.size() - 1;
    if (height <= heights.front())
        return {};
    if (height >= heights.back())
        return {.low = last, .high = last};
    std::size_t i = 0;
    while (i + 1 < last && height > heights[i + 1])
        i++;
    const double span = heights[i + 1] - heights[i];
    return {.low = i, .high = i + 1, .share = span > 0.0 ? (height - heights[i]) / span : 0.0};
}

} // namespace

AeroMap::Reading AeroMap::at(double frontHeight, double rearHeight) const {
    const Between rear = between(rearHeights, rearHeight);
    const Between front = between(frontHeights, frontHeight);
    const auto read = [&](const Table& table) {
        const auto inRow = [&](const std::vector<double>& row) {
            return row[front.low] + (row[front.high] - row[front.low]) * front.share;
        };
        const double low = inRow(table[rear.low]);
        const double high = inRow(table[rear.high]);
        return low + (high - low) * rear.share;
    };
    return {.lift = read(liftFactor), .drag = read(dragFactor), .balance = read(balance)};
}

double HybridData::Dial::nearest(double value) const {
    double best = value;
    double away = std::numeric_limits<double>::infinity();
    for (const double step : steps)
        if (std::abs(step - value) < away) {
            away = std::abs(step - value);
            best = step;
        }
    return best;
}

} // namespace lcd
