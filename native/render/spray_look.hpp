#pragma once

#include "render/camera.hpp"
#include "render/daylight.hpp"
#include "render/rain_look.hpp"

#include <array>
#include <cstdint>
#include <vector>

/// What the water that tyres throw up looks like in a frame (the web's tyre-spray.ts)

namespace lcd {

/// As spray.glsl has it
struct SprayFrame {
    Mat4 toPicture;
    /// The camera's, with how the beams show against the daylight, and whether the wisps are finer
    std::array<float, 4> right;
    std::array<float, 4> up;
    std::array<float, 4> eye;
    /// The sky's light on it, the sun's, and that of the car's rear lamps
    std::array<float, 4> around;
    std::array<float, 4> toSun;
    std::array<float, 4> sun;
    std::array<float, 4> glow;
    /// Daylight::haze
    std::array<float, 4> haze;
    /// With their reach, 0 for none, and with their strength
    std::array<std::array<float, 4>, kMostRainBeams> beamAt;
    std::array<std::array<float, 4>, kMostRainBeams> beamAim;
};
/// @param scene what lights it: its day, sun and beams
SprayFrame sprayFrame(const RainScene& scene, const Camera& camera, float aspect, const Daylight& light,
                      bool fine);

/// The picture that a puff's wisps come from, which repeats: this wide and high, 0 to 255
inline constexpr int kWisps = 64;
std::vector<std::uint8_t> sprayWisps();

} // namespace lcd
