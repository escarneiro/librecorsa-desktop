#include "v4/lut.hpp"

#include "core/jsmath.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace lcd::v4 {

Lut::Lut(const LutPoints& points) {
    if (points.empty())
        throw std::invalid_argument("Lut requires at least one point");
    for (const auto& p : points)
        if (std::isnan(p[0]))
            throw std::invalid_argument("a Lut point has a NaN x");
    LutPoints sorted = points;
    std::ranges::stable_sort(sorted, [](const auto& a, const auto& b) { return a[0] < b[0]; });
    const std::size_t n = sorted.size();
    for (const auto& p : sorted) {
        xs_.push_back(p[0]);
        ys_.push_back(p[1]);
    }
    slopes_.assign(std::max<std::size_t>(n - 1, 1), 0.0);
    for (std::size_t i = 0; i + 1 < n; ++i) {
        const double dx = xs_[i + 1] - xs_[i];
        slopes_[i] = dx == 0.0 ? 0.0 : (ys_[i + 1] - ys_[i]) / dx;
    }
}

double Lut::maxY() const {
    double m = -std::numeric_limits<double>::infinity();
    for (const double y : ys_)
        m = js::max(m, y);
    return m;
}

double Lut::evaluate(double x) const {
    const std::size_t n = xs_.size();
    if (n == 1 || x <= xs_[0])
        return ys_[0];
    if (x >= xs_[n - 1])
        return ys_[n - 1];
    std::size_t lo = 0;
    std::size_t hi = n - 1;
    while (hi - lo > 1) {
        const std::size_t mid = (lo + hi) >> 1;
        if (xs_[mid] <= x)
            lo = mid;
        else
            hi = mid;
    }
    return ys_[lo] + (x - xs_[lo]) * slopes_[lo];
}

} // namespace lcd::v4
