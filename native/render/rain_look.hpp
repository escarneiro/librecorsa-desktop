#pragma once

#include "content/cabin.hpp"
#include "content/headlamps.hpp"
#include "render/camera.hpp"
#include "render/daylight.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

/// What falling rain looks like in a frame (the web's rain-fx.ts), and the headlights' beams that show in it
/// (headlight-cones.ts)

namespace lcd {

/// More streaks than any quality draws at once, and the beams that may light them
inline constexpr std::size_t kMostStreaks = 4800;
inline constexpr std::size_t kMostRainBeams = 4;

/// How many streaks of rain are drawn
/// @param rain 0 to 1
/// @param most in the heaviest rain
std::uint32_t streaksIn(double rain, double most);

/// What rain falls through
struct RainScene {
    /// 0 to 1
    double rain = 0.0;
    /// Thrown up by the cars ahead, 0 to 1
    double spray = 0.0;
    /// m/s, the way it blows
    double windX = 0.0;
    double windZ = 0.0;
    /// 0 by night to 1
    double day = 1.0;
    std::array<float, 4> toSun{};
    /// How much of the sun comes through the clouds, 0 to 1
    double sun = 0.0;
    /// The player's first
    std::span<const RoadBeam> beams{};
    /// Where it doesn't fall, and from the world to that car's axes
    struct Dry {
        CabinRoom room;
        Mat4 toCar;
    };
    std::optional<Dry> dry{};

    /// How hard it looks like raining: spray hangs about like thinner rain
    double falls() const;
};

/// How much of the sun comes through to the rain, 0 to 1
double sunOnRain(const SkyMoment& moment);

/// As rain.vert has it
struct RainFrame {
    Mat4 toPicture;
    Mat4 toCar;
    /// And the rain's clock (s)
    std::array<float, 4> eye;
    /// The camera's (m/s), and how wide a pixel is one metre away
    std::array<float, 4> velocity;
    /// Along x and z; how much the rain hides; and how the beams show against the daylight
    std::array<float, 4> wind;
    /// The sky's light on it, and whether there is a dry room
    std::array<float, 4> around;
    std::array<float, 4> toSun;
    std::array<float, 4> sun;
    std::array<float, 4> low;
    std::array<float, 4> high;
    std::array<float, 4> glass;
    /// With their reach, 0 for none, and with their strength
    std::array<std::array<float, 4>, kMostRainBeams> beamAt;
    std::array<std::array<float, 4>, kMostRainBeams> beamAim;
};

/// Keeps the rain's clock and how fast the camera moves
class RainLook {
public:
    /// To be called in every frame, rain or not
    /// @param seconds since the last frame, 0 while the scene stands still
    /// @param height of the picture, in pixels
    RainFrame frame(double seconds, const RainScene& scene, const Camera& camera, float aspect,
                    double height);

private:
    double clock_ = 0.0;
    std::optional<std::array<double, 3>> eye_;
    std::array<double, 3> moved_{};
    /// Smoothed, so that a cut from one camera to another doesn't throw the rain about
    std::array<double, 3> velocity_{};
};

/// A beam's light on the rain: a cone from the lamp at its origin along z, 1 wide at 1
struct BeamCone {
    Mat4 toWorld;
    float strength;
    /// How high the road under the lamp is
    float road;
};
/// Two for each beam: one before each lamp
/// @param cars the most whose beams show
std::vector<BeamCone> beamCones(std::span<const RoadBeam> beams, double rain, double day, std::size_t cars);

} // namespace lcd
