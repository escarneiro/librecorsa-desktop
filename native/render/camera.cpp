#include "render/camera.hpp"

#include <cmath>
#include <cstddef>

namespace lcd {

namespace {

float dot(const Vec3& a, const Vec3& b) {
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

Vec3 cross(const Vec3& a, const Vec3& b) {
    return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}

Vec3 normalized(const Vec3& v) {
    const float size = std::sqrt(dot(v, v));
    return {v[0] / size, v[1] / size, v[2] / size};
}

} // namespace

Camera cameraAt(const Vec3& position, const Vec3& lookAt, const Vec3& up, float fieldOfView) {
    const Vec3 back = normalized({position[0] - lookAt[0], position[1] - lookAt[1], position[2] - lookAt[2]});
    const Vec3 right = normalized(cross(up, back));
    return {position, {right, cross(back, right), back}, fieldOfView};
}

Camera cameraThrough(const Vec3& position, const Camera::Axes& axes, float left, float right, float bottom,
                     float top) {
    Camera out{position, axes, 2.0F * std::atan((top - bottom) / 2.0F)};
    out.shiftX = -(left + right) / 2.0F / (right - left);
    out.shiftY = -(bottom + top) / 2.0F / (top - bottom);
    return out;
}

PictureRays pictureRays(const Camera& camera, float aspect) {
    const Camera::Axes& axes = camera.axes;
    const float edge = std::tan(camera.fieldOfView / 2.0F);
    // The lens shift moves the picture across: a point's ray is the one 2 × shiftX to its left, and so
    // upwards
    const float shift = 2.0F * camera.shiftX * edge * aspect;
    const float lift = 2.0F * camera.shiftY * edge;
    PictureRays out{};
    for (std::size_t i = 0; i < 3; i++) {
        out.right[i] = axes.right[i] * edge * aspect;
        out.up[i] = axes.up[i] * edge;
        out.back[i] = axes.back[i] + shift * axes.right[i] + lift * axes.up[i];
    }
    return out;
}

Camera OrbitCamera::camera() const {
    const float level = distance * std::cos(pitch);
    const Vec3 position{target[0] + level * std::sin(yaw), target[1] + distance * std::sin(pitch),
                        target[2] + level * std::cos(yaw)};
    return cameraAt(position, target, {0.0F, 1.0F, 0.0F}, fieldOfView);
}

Mat4 Camera::viewProjection(float aspect) const {
    const auto& [right, up, back] = axes;
    const Mat4 view{right[0],
                    up[0],
                    back[0],
                    0.0F, //
                    right[1],
                    up[1],
                    back[1],
                    0.0F, //
                    right[2],
                    up[2],
                    back[2],
                    0.0F, //
                    -dot(right, position),
                    -dot(up, position),
                    -dot(back, position),
                    1.0F};
    // Vulkan's y points down. Depth becomes kNearest / distance, or a little less where there is an end to
    // it, which is 0
    const float beyond = farthest > 0.0F ? kNearest / (farthest - kNearest) : 0.0F;
    const float scale = 1.0F / std::tan(fieldOfView / 2.0F);
    // A shift adds 2 × shiftX to x / w (-1 to 1 across the picture) at every depth, as w is -z; and as much
    // upwards takes 2 × shiftY from y / w
    const Mat4 projection{scale / aspect,
                          0.0F,
                          0.0F,
                          0.0F, //
                          0.0F,
                          -scale,
                          0.0F,
                          0.0F, //
                          -2.0F * shiftX,
                          2.0F * shiftY,
                          beyond,
                          -1.0F, //
                          0.0F,
                          0.0F,
                          kNearest * (1.0F + beyond),
                          0.0F};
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

Mat4 single(const std::array<double, 16>& m) {
    Mat4 out{};
    for (std::size_t i = 0; i < out.size(); i++)
        out[i] = static_cast<float>(m[i]);
    return out;
}

} // namespace lcd
