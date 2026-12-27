#include "render/camera.hpp"

#include <doctest/doctest.h>

#include <cmath>
#include <cstddef>
#include <numbers>

namespace {

/// Where a point of the world is on the picture: x to the right and y down, both -1 to 1, and its depth
lcd::Vec3 seen(const lcd::OrbitCamera& camera, const lcd::Vec3& p, float aspect = 2.0F) {
    const lcd::Mat4 m = camera.camera().viewProjection(aspect);
    std::array<float, 4> clip{};
    for (std::size_t row = 0; row < 4; row++)
        clip[row] = m[row] * p[0] + m[4 + row] * p[1] + m[8 + row] * p[2] + m[12 + row];
    return {clip[0] / clip[3], clip[1] / clip[3], clip[2] / clip[3]};
}

doctest::Approx about(double value) {
    return doctest::Approx(value).epsilon(1e-5).scale(1.0);
}

} // namespace

TEST_CASE("the camera looks at its target from where it is said to be") {
    lcd::OrbitCamera camera;
    camera.target = {1.0F, 2.0F, 3.0F};
    camera.distance = 5.0F;
    CHECK(camera.camera().position[2] == about(8.0));
    for (const float yaw : {0.0F, 1.0F, -2.5F})
        for (const float pitch : {-0.3F, 0.0F, 1.2F}) {
            camera.yaw = yaw;
            camera.pitch = pitch;
            const lcd::Vec3 at = seen(camera, camera.target);
            CHECK(at[0] == about(0.0));
            CHECK(at[1] == about(0.0));
        }
    camera.yaw = static_cast<float>(std::numbers::pi / 2.0);
    camera.pitch = 0.0F;
    CHECK(camera.camera().position[0] == about(6.0));
    camera.pitch = 0.5F;
    CHECK(camera.camera().position[1] > 2.0F);
}

TEST_CASE("right is right, up is up, and nothing is mirrored") {
    lcd::OrbitCamera camera;
    camera.distance = 5.0F;
    // From +z, +x is to the right
    CHECK(seen(camera, {1.0F, 0.0F, 0.0F})[0] > 0.1F);
    CHECK(seen(camera, {0.0F, 1.0F, 0.0F})[1] < -0.1F);
    camera.yaw = static_cast<float>(std::numbers::pi);
    CHECK(seen(camera, {1.0F, 0.0F, 0.0F})[0] < -0.1F);
}

TEST_CASE("the picture's edge is at the field of view, and near is deeper than far") {
    lcd::OrbitCamera camera;
    camera.distance = 5.0F;
    const float edge = 5.0F * std::tan(camera.fieldOfView / 2.0F);
    CHECK(seen(camera, {0.0F, edge, 0.0F})[1] == about(-1.0));
    CHECK(seen(camera, {2.0F * edge, 0.0F, 0.0F})[0] == about(1.0));
    const float near = seen(camera, {0.0F, 0.0F, 4.0F})[2];
    const float middle = seen(camera, {0.0F, 0.0F, 0.0F})[2];
    const float far = seen(camera, {0.0F, 0.0F, -5000.0F})[2];
    CHECK(near < 1.0F);
    CHECK(near > middle);
    CHECK(middle > far);
    CHECK(far > 0.0F);
}

TEST_CASE("the camera's axes are the picture's") {
    lcd::OrbitCamera camera;
    camera.target = {1.0F, 2.0F, 3.0F};
    camera.distance = 5.0F;
    camera.yaw = 2.2F;
    camera.pitch = 0.4F;
    const auto [right, up, back] = camera.camera().axes;
    const auto along = [&](const lcd::Vec3& axis, float metres) {
        return lcd::Vec3{camera.target[0] + axis[0] * metres, camera.target[1] + axis[1] * metres,
                         camera.target[2] + axis[2] * metres};
    };
    const float edge = 5.0F * std::tan(camera.fieldOfView / 2.0F);
    const lcd::Vec3 atRight = seen(camera, along(right, 2.0F * edge));
    CHECK(atRight[0] == about(1.0));
    CHECK(atRight[1] == about(0.0));
    const lcd::Vec3 atTop = seen(camera, along(up, edge));
    CHECK(atTop[0] == about(0.0));
    CHECK(atTop[1] == about(-1.0));
    const lcd::Vec3 eye = along(back, 5.0F);
    for (std::size_t i = 0; i < 3; i++)
        CHECK(eye[i] == about(camera.camera().position[i]));
}

TEST_CASE("a camera may lean") {
    // A quarter turn clockwise: what is up in the world is at the picture's left
    const lcd::Camera camera = lcd::cameraAt({0.0F, 0.0F, 5.0F}, {}, {1.0F, 0.0F, 0.0F}, 0.6F);
    CHECK(camera.axes.up[0] == about(1.0));
    CHECK(camera.axes.right[1] == about(-1.0));
    CHECK(camera.axes.back[2] == about(1.0));
}

TEST_CASE("each place in the picture shows what its ray meets, also where the picture is moved across") {
    lcd::Camera camera = lcd::cameraAt({1.0F, 2.0F, 3.0F}, {4.0F, 1.0F, -5.0F}, {0.0F, 1.0F, 0.0F}, 0.8F);
    camera.shiftX = 0.15F;
    camera.shiftY = -0.1F;
    const lcd::PictureRays rays = lcd::pictureRays(camera, 1.6F);
    const lcd::Mat4 m = camera.viewProjection(1.6F);
    for (const float x : {-1.0F, 0.0F, 0.7F})
        for (const float y : {-1.0F, 0.0F, 0.4F}) {
            // y goes down in the picture
            std::array<float, 4> clip{};
            for (std::size_t row = 0; row < 4; row++) {
                clip[row] = m[12 + row];
                for (std::size_t i = 0; i < 3; i++)
                    clip[row] +=
                        m[4 * i + row] *
                        (camera.position[i] + 30.0F * (x * rays.right[i] - y * rays.up[i] - rays.back[i]));
            }
            CHECK(clip[0] / clip[3] == about(x));
            CHECK(clip[1] / clip[3] == about(y));
        }
}
