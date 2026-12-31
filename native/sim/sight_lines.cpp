#include "sim/sight_lines.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace lcd {

namespace {

constexpr double kCell = 20.0;
constexpr double kNever = std::numeric_limits<double>::infinity();

Vector3 corner(const SightTriangle& triangle, std::size_t i) {
    return {static_cast<double>(triangle.corners[i * 3]), static_cast<double>(triangle.corners[i * 3 + 1]),
            static_cast<double>(triangle.corners[i * 3 + 2])};
}

/// Three.js's Ray.intersectTriangle: a watertight test, which never lets a ray through between two triangles
/// with a common edge
/// @returns how far along the direction it is met
std::optional<double> meets(const Vector3& from, const Vector3& direction, const SightTriangle& triangle,
                            bool frontOnly) {
    const auto parts = [](const Vector3& v) { return std::array{v.x, v.y, v.z}; };
    const std::array d = parts(direction);
    // Along the axis it goes most, the other two in an order that keeps which way the corners go round
    const double ax = std::abs(d[0]), ay = std::abs(d[1]), az = std::abs(d[2]);
    const std::size_t along = ax >= ay && ax >= az ? 0 : ay >= az ? 1 : 2;
    std::size_t across = (along + 1) % 3;
    std::size_t up = (along + 2) % 3;
    if (!(d[along] >= 0.0))
        std::swap(across, up);
    if (d[along] == 0.0)
        return std::nullopt;
    const double shearX = d[across] / d[along], shearY = d[up] / d[along], scale = 1.0 / d[along];
    std::array<double, 3> x{}, y{}, z{};
    for (std::size_t i = 0; i < 3; i++) {
        const std::array p = parts(corner(triangle, i) - from);
        x[i] = p[across] - shearX * p[along];
        y[i] = p[up] - shearY * p[along];
        z[i] = p[along];
    }
    const double u = x[2] * y[1] - y[2] * x[1];
    const double v = x[0] * y[2] - y[0] * x[2];
    const double w = x[1] * y[0] - y[1] * x[0];
    const bool behind = u < 0.0 || v < 0.0 || w < 0.0;
    if (behind && (frontOnly || u > 0.0 || v > 0.0 || w > 0.0))
        return std::nullopt;
    const double det = u + v + w;
    if (det == 0.0)
        return std::nullopt;
    const double scaled = scale * (u * z[0] + v * z[1] + w * z[2]);
    if (det > 0.0 ? scaled < 0.0 : scaled > 0.0)
        return std::nullopt;
    // As far as the place it is met at, as the web measures it
    return distance(from + direction * (scaled / det), from);
}

} // namespace

SightLines::SightLines(std::vector<SightTriangle> triangles) : triangles_(std::move(triangles)) {
    if (triangles_.empty())
        return;
    double highX = -kNever, highZ = -kNever;
    lowX_ = lowZ_ = kNever;
    for (const SightTriangle& triangle : triangles_)
        for (std::size_t i = 0; i < 3; i++) {
            const Vector3 at = corner(triangle, i);
            lowX_ = std::min(lowX_, at.x);
            lowZ_ = std::min(lowZ_, at.z);
            highX = std::max(highX, at.x);
            highZ = std::max(highZ, at.z);
        }
    columns_ = static_cast<std::int64_t>(std::ceil((highX - lowX_) / kCell)) + 1;
    rows_ = static_cast<std::int64_t>(std::ceil((highZ - lowZ_) / kCell)) + 1;
    const auto cellsOf = [&](const SightTriangle& triangle, auto&& visit) {
        const auto [a, b, c] = std::array{corner(triangle, 0), corner(triangle, 1), corner(triangle, 2)};
        const auto cell = [](double at, double low) {
            return static_cast<std::int64_t>(std::floor((at - low) / kCell));
        };
        const std::int64_t left = cell(std::min({a.x, b.x, c.x}), lowX_);
        const std::int64_t right = cell(std::max({a.x, b.x, c.x}), lowX_);
        const std::int64_t last = cell(std::max({a.z, b.z, c.z}), lowZ_);
        for (std::int64_t row = cell(std::min({a.z, b.z, c.z}), lowZ_); row <= last; row++)
            for (std::int64_t column = left; column <= right; column++)
                visit(static_cast<std::size_t>(row * columns_ + column));
    };
    // Counted, then filed
    starts_.assign(static_cast<std::size_t>(columns_ * rows_) + 1, 0);
    for (const SightTriangle& triangle : triangles_)
        cellsOf(triangle, [&](std::size_t cell) { starts_[cell + 1]++; });
    for (std::size_t c = 1; c < starts_.size(); c++)
        starts_[c] += starts_[c - 1];
    items_.resize(starts_.back());
    std::vector<std::uint32_t> next(starts_.begin(), starts_.end() - 1);
    for (std::uint32_t i = 0; i < triangles_.size(); i++)
        cellsOf(triangles_[i], [&](std::size_t cell) { items_[next[cell]++] = i; });
}

/// Through the cells from one place to the other, seen from above (Amanatides and Woo), until `visit` returns
/// true. It is given each one's triangles, and how far the look goes on in it, as a share of the way.
template <typename Visit>
void SightLines::walk(const Vector3& from, const Vector3& direction, double far, Visit&& visit) const {
    if (triangles_.empty() || !(far > 0.0))
        return;
    struct Axis {
        std::int64_t at, end, step;
        /// How much of the way a cell takes, and where the next one begins
        double each, next;
    };
    const auto axis = [&](double start, double low, double way) {
        const double a = (start - low) / kCell;
        const double b = a + (way * far) / kCell;
        const double at = std::floor(a);
        const double length = std::abs(b - a);
        Axis out{static_cast<std::int64_t>(at), static_cast<std::int64_t>(std::floor(b)),
                 b > a   ? 1
                 : b < a ? -1
                         : 0,
                 kNever, kNever};
        if (length > 0.0) {
            out.each = 1.0 / length;
            out.next = (b > a ? at + 1.0 - a : a - at) * out.each;
        }
        return out;
    };
    Axis x = axis(from.x, lowX_, direction.x);
    Axis z = axis(from.z, lowZ_, direction.z);
    while (true) {
        if (x.at >= 0 && z.at >= 0 && x.at < columns_ && z.at < rows_) {
            const auto cell = static_cast<std::size_t>(z.at * columns_ + x.at);
            if (visit(starts_[cell], starts_[cell + 1], std::min({x.next, z.next, 1.0})))
                return;
        }
        if (x.at == x.end && z.at == z.end)
            return;
        Axis& nearer = x.next < z.next ? x : z;
        if (nearer.next > 1.0)
            return;
        nearer.at += nearer.step;
        nearer.next += nearer.each;
    }
}

bool SightLines::blocked(const Vector3& from, const Vector3& direction, double far) const {
    bool out = false;
    walk(from, direction, far, [&](std::uint32_t first, std::uint32_t end, double) {
        out = std::any_of(items_.begin() + first, items_.begin() + end, [&](std::uint32_t i) {
            const std::optional<double> at = meets(from, direction, triangles_[i], !triangles_[i].twoSided);
            return at && *at <= far;
        });
        return out;
    });
    return out;
}

std::optional<SightLines::Hit> SightLines::nearest(const Vector3& from, const Vector3& direction,
                                                   double far) const {
    double best = kNever;
    const SightTriangle* met = nullptr;
    walk(from, direction, far, [&](std::uint32_t first, std::uint32_t end, double leaves) {
        for (std::uint32_t k = first; k < end; k++) {
            const SightTriangle& triangle = triangles_[items_[k]];
            const std::optional<double> at = meets(from, direction, triangle, false);
            if (at && *at < best && *at <= far) {
                best = *at;
                met = &triangle;
            }
        }
        // What lies in the cells beyond is farther
        return best <= leaves * far;
    });
    if (met == nullptr)
        return std::nullopt;
    const Vector3 a = corner(*met, 0);
    const Vector3 normal = cross(corner(*met, 1) - a, corner(*met, 2) - a);
    return Hit{best, normalized(normal), !met->twoSided && dot(normal, direction) > 0.0};
}

} // namespace lcd
