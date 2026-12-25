#include "render/cloud_cascades.hpp"

#include "core/jsmath.hpp"

#include <algorithm>
#include <cmath>

namespace lcd {

namespace {

using Point = std::array<double, 3>;

/// Between even parts (0) and parts that each reach as many times farther (1)
constexpr double kUneven = 0.6;

double dot(const Point& a, const Point& b) {
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}
Point cross(const Point& a, const Point& b) {
    return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}
Point unit(const Point& a) {
    const double length = std::sqrt(dot(a, a));
    return {a[0] / length, a[1] / length, a[2] / length};
}
Point wide(const Vec3& v) {
    return {double{v[0]}, double{v[1]}, double{v[2]}};
}
double apart(const Point& a, const Point& b) {
    return std::sqrt(dot({a[0] - b[0], a[1] - b[1], a[2] - b[2]}, {a[0] - b[0], a[1] - b[1], a[2] - b[2]}));
}

} // namespace

CloudCascades cloudCascades(const Camera& camera, float aspect, const std::array<double, 3>& toSun,
                            std::size_t count) {
    CloudCascades out;
    out.toSun = toSun;
    out.right = unit(cross(std::abs(toSun[1]) > 0.9999 ? Point{0.0, 0.0, 1.0} : Point{0.0, 1.0, 0.0}, toSun));
    out.up = cross(toSun, out.right);

    const double tall = std::tan(double{camera.fieldOfView} / 2.0);
    // The rays through the picture's corners, one metre deep, as the camera has them
    std::array<Point, 4> corners{};
    for (std::size_t i = 0; i < 4; i++)
        corners[i] = {((i < 2 ? 1.0 : -1.0) - 2.0 * double{camera.shiftX}) * tall * double{aspect},
                      ((i == 0 || i == 3 ? 1.0 : -1.0) - 2.0 * double{camera.shiftY}) * tall, -1.0};
    const auto at = [&](std::size_t corner, double depth) {
        return Point{corners[corner][0] * depth, corners[corner][1] * depth, -depth};
    };
    const Point right = wide(camera.axes.right);
    const Point up = wide(camera.axes.up);
    const Point back = wide(camera.axes.back);
    const Point eye = wide(camera.position);
    const auto inWorld = [&](const Point& p) {
        Point way{};
        for (std::size_t k = 0; k < 3; k++)
            way[k] = eye[k] + right[k] * p[0] + up[k] * p[1] + back[k] * p[2];
        return way;
    };

    constexpr double kDepth = kCloudShadowReach - kCloudShadowNear;
    double from = 0.0;
    for (std::size_t i = 0; i < count; i++) {
        CloudCascade& map = out.maps[i];
        const double share = static_cast<double>(i + 1) / static_cast<double>(count);
        const double even = (kCloudShadowNear + kDepth * share) / kCloudShadowReach;
        const double farther =
            kCloudShadowNear * std::pow(kCloudShadowReach / kCloudShadowNear, share) / kCloudShadowReach;
        map.begin = from;
        map.end = even + (farther - even) * kUneven;
        const bool last = i + 1 == count;
        const double nearest = kCloudShadowNear + kDepth * map.begin;
        const double farthest = last ? kCloudShadowReach : kCloudShadowNear + kDepth * map.end;

        double across =
            std::max(apart(at(0, farthest), at(2, farthest)), apart(at(0, farthest), at(2, nearest)));
        // It reaches a little into the next one, for a soft change
        across += 0.25 * farthest * farthest / kDepth;
        map.radius = across / 2.0;

        std::array<double, 2> least{};
        std::array<double, 2> most{};
        for (std::size_t c = 0; c < 8; c++) {
            const Point p = inWorld(at(c % 4, c < 4 ? nearest : farthest));
            const std::array place{dot(p, out.right), dot(p, out.up)};
            for (std::size_t k = 0; k < 2; k++) {
                least[k] = c == 0 ? place[k] : std::min(least[k], place[k]);
                most[k] = c == 0 ? place[k] : std::max(most[k], place[k]);
            }
        }
        // By whole pixels, so that edges don't crawl
        const double pixel = across / static_cast<double>(kCloudShadowSize);
        for (std::size_t k = 0; k < 2; k++)
            map.middle[k] = js::round((least[k] + most[k]) / 2.0 / pixel) * pixel;
        from = map.end;
    }
    return out;
}

} // namespace lcd
