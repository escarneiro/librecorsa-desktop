#include "render/sun_cascades.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace lcd {

namespace {

using Point = std::array<double, 3>;

/// The share of a cascade in which the next one shows through more and more
constexpr double kFade = 0.1;
/// Nearer to the maps' ceiling than this nothing throws a shadow (m)
constexpr double kShadowNear = 1.0;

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

Point between(const Point& a, const Point& b, double share) {
    return {a[0] + (b[0] - a[0]) * share, a[1] + (b[1] - a[1]) * share, a[2] + (b[2] - a[2]) * share};
}

Point wide(const Vec3& v) {
    return {double{v[0]}, double{v[1]}, double{v[2]}};
}

} // namespace

std::array<SunCascade, kSunCascades> sunCascades(const Camera& camera, float aspect, const Vec3& toSun,
                                                 const SunShadowShape& shape) {
    // Kept free around each map, so that smoothing never reads the other's
    const double inset = std::min(0.25, (std::ceil(shape.radius) + 1.0) / shape.mapSize);
    const double pixels = shape.mapSize * (1.0 - 2.0 * inset);
    const double near = shape.viewNear;
    const double far = shape.reach;
    // Between even slices and slices that each reach as many times farther
    std::array<double, kSunCascades + 1> splits{};
    for (std::size_t i = 0; i <= kSunCascades; i++) {
        const double amount = static_cast<double>(i) / static_cast<double>(kSunCascades);
        splits[i] = (near + (far - near) * amount + near * std::pow(far / near, amount)) * 0.5;
    }
    splits.front() = near;
    splits.back() = far;

    // The sun's own directions: it looks along -back
    const Point back = unit(wide(toSun));
    const Point upwards = std::abs(back[1]) > 0.99 ? Point{0.0, 0.0, 1.0} : Point{0.0, 1.0, 0.0};
    const Point right = unit(cross(upwards, back));
    const Point up = cross(back, right);
    const auto fromSun = [&](const Point& p) { return Point{dot(right, p), dot(up, p), dot(back, p)}; };

    // The corners of what the camera sees, at the nearest and at the shadows' reach
    const Point eye = wide(camera.position);
    const double tall = std::tan(double{camera.fieldOfView} / 2.0);
    std::array<Point, 4> nearCorners{};
    std::array<Point, 4> farCorners{};
    double ceiling = -std::numeric_limits<double>::infinity();
    for (std::size_t i = 0; i < 4; i++) {
        const double x = (i < 2 ? 1.0 : -1.0) - 2.0 * double{camera.shiftX};
        const double y = i == 0 || i == 3 ? 1.0 : -1.0;
        Point ray{};
        for (std::size_t k = 0; k < 3; k++)
            ray[k] = double{camera.axes.right[k]} * x * tall * double{aspect} +
                     double{camera.axes.up[k]} * y * tall - double{camera.axes.back[k]};
        const auto at = [&](double depth) {
            return fromSun({eye[0] + ray[0] * depth, eye[1] + ray[1] * depth, eye[2] + ray[2] * depth});
        };
        nearCorners[i] = at(near);
        farCorners[i] = at(far);
        ceiling = std::max({ceiling, nearCorners[i][2], farCorners[i][2]});
    }
    // Things outside of the picture throw shadows into it too, up to this much nearer the sun
    ceiling += far;

    std::array<SunCascade, kSunCascades> out{};
    double begin = near;
    for (std::size_t i = 0; i < kSunCascades; i++) {
        const double end = splits[i + 1];
        const double fadeStart = end - kFade * (end - splits[i]);
        // A ball around the slice, which is as big whichever way the camera looks
        std::array<Point, 8> corners{};
        Point centre{};
        for (std::size_t j = 0; j < 4; j++) {
            corners[j * 2] = between(nearCorners[j], farCorners[j], (begin - near) / (far - near));
            corners[j * 2 + 1] = between(nearCorners[j], farCorners[j], (end - near) / (far - near));
        }
        for (const Point& corner : corners)
            for (std::size_t k = 0; k < 3; k++)
                centre[k] += corner[k] / 8.0;
        double radius = 0.0;
        double lowest = std::numeric_limits<double>::infinity();
        for (const Point& corner : corners) {
            const Point away{corner[0] - centre[0], corner[1] - centre[1], corner[2] - centre[2]};
            radius = std::max(radius, std::sqrt(dot(away, away)));
            lowest = std::min(lowest, corner[2]);
        }
        // By whole pixels, with half a pixel to spare for it
        radius /= 1.0 - 1.0 / pixels;
        const double pixel = 2.0 * radius / pixels;
        const double x = std::floor(centre[0] / pixel + 0.5) * pixel;
        const double y = std::floor(centre[1] / pixel + 0.5) * pixel;
        const double depth = ceiling - lowest + kShadowNear;

        SunCascade& cascade = out[i];
        const double tileX = static_cast<double>(i) + inset;
        for (std::size_t column = 0; column < 4; column++) {
            const bool place = column == 3;
            const double clipX = (place ? -x : right[column]) / radius;
            const double clipY = (place ? -y : up[column]) / radius;
            // 1 at the ceiling, 0 at the end
            const double clipZ = (place ? depth - ceiling : back[column]) / depth;
            const double w = place ? 1.0 : 0.0;
            const double share = 1.0 - 2.0 * inset;
            const std::size_t at = column * 4;
            cascade.draw[at] = static_cast<float>(clipX);
            cascade.draw[at + 1] = static_cast<float>(clipY);
            cascade.draw[at + 2] = static_cast<float>(clipZ);
            cascade.draw[at + 3] = static_cast<float>(w);
            cascade.look[at] =
                static_cast<float>((clipX * 0.5 * share + w * (0.5 * share + tileX)) / double{kSunCascades});
            cascade.look[at + 1] = static_cast<float>(clipY * 0.5 * share + w * (0.5 * share + inset));
            cascade.look[at + 2] = static_cast<float>(clipZ);
            cascade.look[at + 3] = static_cast<float>(w);
        }
        cascade.begin = i == 0 ? -1e10F : static_cast<float>(begin);
        cascade.end = static_cast<float>(end);
        cascade.fadeStart = static_cast<float>(fadeStart);
        cascade.viewport = {static_cast<float>(tileX * shape.mapSize),
                            static_cast<float>(inset * shape.mapSize), static_cast<float>(pixels),
                            static_cast<float>(pixels)};
        // Each also covers where the one before it fades out
        begin = fadeStart;
    }
    return out;
}

} // namespace lcd
