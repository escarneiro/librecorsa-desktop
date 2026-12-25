#include "render/cloud_field.hpp"

#include "embedded/kClouds.hpp"

#include <algorithm>
#include <cmath>

namespace lcd {

namespace {

// As in clouds.glsl
constexpr double kGlobe = 6360000.0;
constexpr double kShapeRepeat = 0.0003;
constexpr double kDetailRepeat = 0.006;
/// How far down the shapes are carried while the pattern goes by one repeat (m), so that clouds change as
/// they go
constexpr double kEvolution = 2e4;

constexpr std::size_t kShapeBytes = CloudNoise::kShapeSize * CloudNoise::kShapeSize * CloudNoise::kShapeSize;
constexpr std::size_t kDetailBytes =
    CloudNoise::kDetailSize * CloudNoise::kDetailSize * CloudNoise::kDetailSize;
static_assert(sizeof kClouds ==
              kShapeBytes + kDetailBytes + 4 * CloudNoise::kPatternSize * CloudNoise::kPatternSize);

float inTile(double x) {
    return static_cast<float>(x - std::floor(x));
}

std::array<float, 4> four(const std::array<double, 3>& v, double last) {
    return {static_cast<float>(v[0]), static_cast<float>(v[1]), static_cast<float>(v[2]),
            static_cast<float>(last)};
}
std::array<float, 4> four(const Vec3& v, double last) {
    return {v[0], v[1], v[2], static_cast<float>(last)};
}

} // namespace

CloudField cloudField(const CloudRecipe& recipe, const CloudSky& sky, const std::array<double, 2>& drifted,
                      const std::array<float, 4>& toSun) {
    CloudField out{};
    for (std::size_t i = 0; i < kCloudLayers; i++) {
        const CloudLayer& l = sky.layers[i];
        out.layers[i] = {static_cast<float>(l.altitude), static_cast<float>(l.altitude + l.height),
                         static_cast<float>(l.density),  static_cast<float>(l.shape),
                         static_cast<float>(l.detail),   static_cast<float>(l.exponent),
                         static_cast<float>(l.bias),     static_cast<float>(l.filter)};
        out.throwing[i] = l.shadow ? 1.0F : 0.0F;
    }
    const std::array offset{recipe.offset[0] + drifted[0], recipe.offset[1] + drifted[1]};
    const double carried = std::hypot(offset[0], offset[1]) * kEvolution;
    const ToGlobe& turn = toGlobe();
    for (std::size_t i = 0; i < 3; i++) {
        // The world's origin is that far up on the globe: too far for a float to tell metres apart
        const double up = turn[i][1];
        out.globe[i] = {static_cast<float>(turn[i][0]), static_cast<float>(up),
                        static_cast<float>(turn[i][2]),
                        inTile(up * (kGlobe - carried) * kShapeRepeat + recipe.shapeOffset[i])};
        out.detail[i] = inTile(up * kGlobe * kDetailRepeat + recipe.shapeOffset[(i + 1) % 3]);
    }
    out.detail[3] = static_cast<float>(carried);
    out.pattern = {static_cast<float>(recipe.repeat), inTile(offset[0]), inTile(offset[1]),
                   static_cast<float>(sky.coverage)};
    const CloudHeights heights = cloudHeights(sky);
    out.heights = {static_cast<float>(heights.lowest), static_cast<float>(heights.highest),
                   static_cast<float>(heights.shadowLowest), static_cast<float>(heights.shadowHighest)};
    out.toSun = toSun;
    return out;
}

CloudCare cloudCare(CloudDetail detail) {
    return detail == CloudDetail::High ? CloudCare{500.0F, 50.0F, 2e5F, 0.01F, 2.0F, 1.0F, 1.0F, 0.0F}
                                       : CloudCare{200.0F, 100.0F, 1e5F, 0.1F, 1.0F, 0.0F, 0.0F, 0.0F};
}

CloudCare sunCare(CloudDetail detail) {
    return detail == CloudDetail::High ? CloudCare{50.0F, 100.0F, 0.0F, 1e-4F, 0.0F, 0.0F, 1.0F, 0.0F}
                                       : CloudCare{25.0F, 100.0F, 0.0F, 0.01F, 0.0F, 0.0F, 0.0F, 0.0F};
}

std::size_t cloudMapCount(CloudDetail detail) {
    return detail == CloudDetail::High ? 3 : detail == CloudDetail::Medium ? 2 : 0;
}

double cloudScale(CloudDetail detail) {
    return detail == CloudDetail::High ? 1.0 : 0.75;
}

CloudMaps cloudMaps(const CloudCascades& cascades, const Camera& camera, std::size_t count) {
    CloudMaps out{};
    out.right = four(cascades.right, static_cast<double>(count));
    out.up = four(cascades.up, 0.0);
    out.eye = four(camera.position, kCloudShadowNear);
    const Vec3& back = camera.axes.back;
    out.ahead = four(Vec3{-back[0], -back[1], -back[2]}, kCloudShadowReach);
    for (std::size_t i = 0; i < count; i++) {
        const CloudCascade& map = cascades.maps[i];
        out.maps[i].place = {static_cast<float>(map.middle[0]), static_cast<float>(map.middle[1]),
                             static_cast<float>(map.radius), 0.0F};
        out.maps[i].span = {static_cast<float>(map.begin), static_cast<float>(map.end), 0.0F, 0.0F};
    }
    return out;
}

CloudNoise cloudNoise() {
    const std::span<const std::byte> all = std::as_bytes(std::span(kClouds));
    return {all.first(kShapeBytes), all.subspan(kShapeBytes, kDetailBytes),
            all.subspan(kShapeBytes + kDetailBytes)};
}

} // namespace lcd
