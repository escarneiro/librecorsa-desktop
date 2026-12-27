#pragma once

#include "content/windscreen.hpp"
#include "render/camera.hpp"
#include "sim/windscreen_water.hpp"

#include <array>
#include <cstdint>
#include <vector>

/// What the shaders of the water on the driver's glass are told (the web's windscreen-water.ts)
namespace lcd {

/// How finely it is drawn
enum class GlassWaterDetail { Low, Medium, High };

/// A drop on the water map: how high the water stands on the glass, and its slope
struct DrawnDrop {
    /// Across and up the glass, its radius (m), and what its outline is chosen by
    std::array<float, 4> drop;
    /// The way it runs, as long as it is drawn out
    std::array<float, 2> stretch;
};
/// The largest that is drawn (m)
float largestDrawn(WindscreenWater::On on);
std::vector<DrawnDrop> drawnDrops(const WindscreenWater& water);

/// At most this many blades leave a film
constexpr std::size_t kMostBlades = 4;

/// The shaders' uniform block (glass_water.glsl). All directions on the screen are upwards positive.
struct GlassWaterLook {
    /// From the car's model to the picture
    Mat4 toPicture;
    /// The windscreen's frame in the model
    std::array<float, 4> origin;
    std::array<float, 4> across;
    std::array<float, 4> up;
    std::array<float, 4> out;
    /// Its lower corner there, and 1 over its width and height
    std::array<float, 4> rect;
    /// Its width and height, and the picture's in pixels
    std::array<float, 4> extent;
    /// On the screen: along the windscreen's width and up it, as long as 1
    std::array<float, 4> directions;
    /// Back along the car and up
    std::array<float, 4> sideDirections;
    /// The windscreen against the whole screen: how far its width goes across and up, then its height...
    std::array<float, 4> mapToScreen;
    /// ...and the other way round
    std::array<float, 4> screenToMap;
    /// How wet the side windows are, how far their beads have slid and how drawn out they are; 1 for the
    /// finest beads, too
    std::array<float, 4> sides;
    /// The sky's light on drops; 1 to keep what a drop shows on the glass
    std::array<float, 4> sky;
    /// Their pivots (m), where they are and where their strokes began (rad)
    std::array<std::array<float, 4>, kMostBlades> bladeAt;
    /// Where they begin and end, how far their lines pass by the pivot (m), and how fast they go (rad/s)
    std::array<std::array<float, 4>, kMostBlades> bladeShape;
    /// How many; 1 if the shader draws them, as the car's model has none
    std::array<float, 4> blades;
};
static_assert(sizeof(GlassWaterLook) == 64 + 16 * 13 + 32 * kMostBlades);

/// The inside of a closed car, where no rain wets anything while the eye is in it. Two sums for a place in
/// the world, the product with the first three numbers and the last: under the windscreen the first is less
/// than 0, and between the doors the second from -1 to 1.
struct DryCabin {
    std::array<float, 4> glass{};
    std::array<float, 4> doors{0.0F, 0.0F, 0.0F, 2.0F};
};
/// @param body from the car's model to the world
DryCabin dryCabin(const Windscreen& glass, const Matrix& body);

/// @param glass null for an open car
/// @param body from the model to the world
/// @param light the sky's brightness, 0 to 1
GlassWaterLook glassWaterLook(const WindscreenWater& water, const Windscreen* glass, bool ownWipers,
                              const Mat4& body, const Camera& camera, float aspect,
                              const std::array<float, 2>& pixels, double light, GlassWaterDetail detail);

} // namespace lcd
