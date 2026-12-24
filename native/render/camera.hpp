#pragma once

#include <array>

namespace lcd {

using Vec3 = std::array<float, 3>;
/// Column by column, as shaders have them
using Mat4 = std::array<float, 16>;

/// Metres and radians; y is up in the world
struct Camera {
    /// Its own directions in the world, each one metre long. It looks along -back.
    struct Axes {
        Vec3 right;
        Vec3 up;
        Vec3 back;
    };

    /// Nothing nearer than this is drawn
    static constexpr float kNearest = 0.05F;

    Vec3 position;
    Axes axes;
    /// From the picture's bottom to its top
    float fieldOfView;
    /// Moves the picture across without turning the camera (a lens shift, as three.js's view offset): what it
    /// looks at sits this share of the picture's width right of the middle
    float shiftX = 0.0F;
    /// The same upwards: this share of the picture's height over the middle
    float shiftY = 0.0F;
    /// Nothing farther than this is drawn, or 0 for no such end
    float farthest = 0.0F;

    /// From the world to Vulkan's clip space, with depth as in depth.hpp
    /// @param aspect the picture's width over its height
    Mat4 viewProjection(float aspect) const;
};

/// From the camera to what each point of its picture shows: x right + y up - back, with x and y from -1 to 1
struct PictureRays {
    // The fourth numbers are for whatever a shader wants beside them
    std::array<float, 4> right;
    std::array<float, 4> up;
    std::array<float, 4> back;
};
PictureRays pictureRays(const Camera& camera, float aspect);

/// A camera that shows no more than a window: from `left` to `right` and from `bottom` to `top`, one metre
/// away. The picture's aspect has to be the window's.
Camera cameraThrough(const Vec3& position, const Camera::Axes& axes, float left, float right, float bottom,
                     float top);

/// A camera that looks from one point to another
/// @param up what is upwards in the picture, as near as can be; not along the way it looks
Camera cameraAt(const Vec3& position, const Vec3& lookAt, const Vec3& up, float fieldOfView);

/// A camera that looks at a point from around it
struct OrbitCamera {
    Vec3 target{0.0F, 0.0F, 0.0F};
    /// 0 looks from +z, a quarter turn from +x
    float yaw = 0.0F;
    /// From level upwards; has to stay short of straight up and down
    float pitch = 0.0F;
    float distance = 1.0F;
    float fieldOfView = 0.6F;

    Camera camera() const;
};

Mat4 multiply(const Mat4& a, const Mat4& b);
/// In single precision, as shaders want it
Mat4 single(const std::array<double, 16>& m);

} // namespace lcd
