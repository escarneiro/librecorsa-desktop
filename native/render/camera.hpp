#pragma once

#include <array>

namespace lcd {

using Vec3 = std::array<float, 3>;
/// Column by column, as shaders have them
using Mat4 = std::array<float, 16>;

/// A camera that looks at a point from around it. Metres and radians; y is up.
struct OrbitCamera {
    Vec3 target{0.0F, 0.0F, 0.0F};
    /// 0 looks from +z, a quarter turn from +x
    float yaw = 0.0F;
    /// From level upwards; has to stay short of straight up and down
    float pitch = 0.0F;
    float distance = 1.0F;
    /// From the picture's bottom to its top
    float fieldOfView = 0.6F;

    /// Its own directions in the world, each one metre long. It looks along -back.
    struct Axes {
        Vec3 right;
        Vec3 up;
        Vec3 back;
    };
    Axes axes() const;
    Vec3 position() const;
    /// From the world to Vulkan's clip space, with depth as in depth.hpp and nothing too far to be seen
    /// @param aspect the picture's width over its height
    Mat4 viewProjection(float aspect) const;
};

Mat4 multiply(const Mat4& a, const Mat4& b);

/// Puts a thing that faces +z somewhere, turned by `yaw`: 0 keeps it, a quarter turn faces it to +x
Mat4 placement(const Vec3& at, float yaw);

} // namespace lcd
