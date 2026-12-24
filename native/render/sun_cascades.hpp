#pragma once

#include "render/camera.hpp"

#include <array>
#include <cstddef>

namespace lcd {

/// How many shadow maps the sun has: one for what is near, one for what is far
constexpr std::size_t kSunCascades = 2;

/// What the sun's shadows are drawn with, as Three.js's SunLightShadow has them
struct SunShadowShape {
    /// Pixels along each side of one cascade's map; the two lie beside each other
    double mapSize = 2048.0;
    /// The widest that a shadow's edge is smoothed (pixels of the map)
    double radius = 9.0;
    /// How far from the camera there are shadows (m)
    double reach = 250.0;
    /// The view's nearest, which only decides where one cascade ends and the next begins (m)
    double viewNear = 0.12;
};

struct SunCascade {
    /// From the world to the clip space its map is drawn in: y goes up the rows as they lie in memory, depth
    /// is 1 nearest the sun
    Mat4 draw;
    /// From the world to the place in both maps' picture (x and y from 0 to 1) and the depth there
    Mat4 look;
    /// How far into the picture it is used from and to, and from where the next one shows through (m)
    float begin;
    float end;
    float fadeStart;
    /// Its part of the picture, in pixels
    std::array<float, 4> viewport;
};

/// The sun's shadow maps for a camera: each covers a slice of what the camera sees, whichever way it turns,
/// and moves by whole pixels, so that edges don't crawl
/// @param toSun one metre long
std::array<SunCascade, kSunCascades> sunCascades(const Camera& camera, float aspect, const Vec3& toSun,
                                                 const SunShadowShape& shape);

} // namespace lcd
