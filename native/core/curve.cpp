#include "core/curve.hpp"

#include "core/jsmath.hpp"

#include <algorithm>
#include <cstddef>
#include <limits>
#include <stdexcept>
#include <utility>

namespace lcd {

Curve::Curve(CurvePoints points) : points_(std::move(points)) {
    if (points_.empty())
        throw std::invalid_argument("a curve needs at least one point");
    std::ranges::stable_sort(points_, {}, &CurvePoint::x);
    for (std::size_t i = 0; i + 1 < points_.size(); i++) {
        const double dx = points_[i + 1].x - points_[i].x;
        slopes_.push_back(dx != 0.0 ? (points_[i + 1].y - points_[i].y) / dx : 0.0);
    }
}

double Curve::at(double x) const {
    if (points_.size() == 1 || x <= points_.front().x)
        return points_.front().y;
    if (x >= points_.back().x)
        return points_.back().y;
    std::size_t low = 0;
    std::size_t high = points_.size() - 1;
    while (high - low > 1) {
        const std::size_t middle = (low + high) / 2;
        if (points_[middle].x <= x)
            low = middle;
        else
            high = middle;
    }
    return points_[low].y + (x - points_[low].x) * slopes_[low];
}

double Curve::highest() const {
    double highest = -std::numeric_limits<double>::infinity();
    for (const CurvePoint& p : points_)
        highest = js::max(highest, p.y);
    return highest;
}

} // namespace lcd
