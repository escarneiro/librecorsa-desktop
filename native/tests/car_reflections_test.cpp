#include "render/car_reflections.hpp"

#include <doctest/doctest.h>

#include <array>
#include <cmath>

namespace {

using lcd::Vec3;

/// Where a direction is in a cube map, as Vulkan has it ("Cube Map Face Selection"): from -1 to 1 rightwards
/// and downwards
std::array<float, 2> inCubeMap(std::uint32_t side, const Vec3& d) {
    const auto [x, y, z] = d;
    const std::array<std::array<float, 3>, 6> faces{
        {{-z, -y, x}, {z, -y, -x}, {x, z, y}, {x, -z, -y}, {x, -y, z}, {-x, -y, -z}}};
    const auto [s, t, major] = faces.at(side);
    REQUIRE(major > 0.0F);
    return {s / major, t / major};
}

TEST_CASE("each side of what the car reflects is seen as cube maps have it") {
    const Vec3 car{120.0F, 7.0F, -45.0F};
    // The middle of each, in the order of Vulkan's layers, and its neighbours
    const std::array<Vec3, 6> middles{{{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}}};
    for (std::uint32_t side = 0; side < 6; side++) {
        CAPTURE(side);
        const lcd::Mat4 m = lcd::CarReflections::camera(side, car).viewProjection(1.0F);
        for (std::size_t i = 0; i < 6; i++) {
            CAPTURE(i);
            Vec3 d{};
            for (std::size_t axis = 0; axis < 3; axis++)
                d[axis] = middles[side][axis] + (i / 2 == side / 2 ? 0.0F : 0.7F * middles[i][axis]);
            // 1.1 m over the car
            const Vec3 at{car[0] + 20 * d[0], car[1] + 1.1F + 20 * d[1], car[2] + 20 * d[2]};
            std::array<float, 4> clip{};
            for (std::size_t row = 0; row < 4; row++)
                clip[row] = m[row] * at[0] + m[4 + row] * at[1] + m[8 + row] * at[2] + m[12 + row];
            const std::array<float, 2> expected = inCubeMap(side, d);
            CHECK(clip[0] / clip[3] == doctest::Approx(expected[0]).epsilon(1e-4));
            CHECK(clip[1] / clip[3] == doctest::Approx(expected[1]).epsilon(1e-4));
            CHECK(clip[3] == doctest::Approx(20.0F).epsilon(1e-4));
        }
    }
}

TEST_CASE("nothing is reflected from farther than 350 m") {
    const lcd::Mat4 m = lcd::CarReflections::camera(0, {}).viewProjection(1.0F);
    const auto depth = [&](float distance) {
        return (m[2] * distance + m[6] * 1.1F + m[14]) / (m[3] * distance + m[7] * 1.1F + m[15]);
    };
    CHECK(depth(0.05F) == doctest::Approx(1.0F).epsilon(1e-6));
    CHECK(std::abs(depth(350.0F)) < 2e-7F);
    CHECK(depth(349.0F) > 0.0F);
    CHECK(depth(351.0F) < 0.0F);
    CHECK(depth(10.0F) > depth(20.0F));
}

} // namespace
