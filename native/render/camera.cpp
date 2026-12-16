#include "render/camera.hpp"

#include <cmath>
#include <cstddef>

namespace lcd {

namespace {

/// Nothing nearer than this is drawn
constexpr float kNear = 0.05F;

float dot(const Vec3& a, const Vec3& b) {
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

} // namespace

OrbitCamera::Axes OrbitCamera::axes() const {
    const Vec3 back{std::cos(pitch) * std::sin(yaw), std::sin(pitch), std::cos(pitch) * std::cos(yaw)};
    const Vec3 right{std::cos(yaw), 0.0F, -std::sin(yaw)};
    const Vec3 up{back[1] * right[2] - back[2] * right[1], back[2] * right[0] - back[0] * right[2],
                  back[0] * right[1] - back[1] * right[0]};
    return {right, up, back};
}

Vec3 OrbitCamera::position() const {
    const float level = distance * std::cos(pitch);
    return {target[0] + level * std::sin(yaw), target[1] + distance * std::sin(pitch),
            target[2] + level * std::cos(yaw)};
}

Mat4 OrbitCamera::viewProjection(float aspect) const {
    const auto [right, up, back] = axes();
    const Vec3 eye = position();
    const Mat4 view{right[0],         up[0],         back[0],         0.0F, //
                    right[1],         up[1],         back[1],         0.0F, //
                    right[2],         up[2],         back[2],         0.0F, //
                    -dot(right, eye), -dot(up, eye), -dot(back, eye), 1.0F};
    // Vulkan's y points down. Depth becomes kNear / distance.
    const float scale = 1.0F / std::tan(fieldOfView / 2.0F);
    const Mat4 projection{scale / aspect, 0.0F,   0.0F,  0.0F,  //
                          0.0F,           -scale, 0.0F,  0.0F,  //
                          0.0F,           0.0F,   0.0F,  -1.0F, //
                          0.0F,           0.0F,   kNear, 0.0F};
    return multiply(projection, view);
}

Mat4 multiply(const Mat4& a, const Mat4& b) {
    Mat4 out{};
    for (std::size_t column = 0; column < 4; column++)
        for (std::size_t row = 0; row < 4; row++)
            for (std::size_t i = 0; i < 4; i++)
                out[column * 4 + row] += a[i * 4 + row] * b[column * 4 + i];
    return out;
}

Mat4 placement(const Vec3& at, float yaw) {
    const float c = std::cos(yaw);
    const float s = std::sin(yaw);
    return {c, 0.0F, -s, 0.0F, 0.0F, 1.0F, 0.0F, 0.0F, s, 0.0F, c, 0.0F, at[0], at[1], at[2], 1.0F};
}

} // namespace lcd
