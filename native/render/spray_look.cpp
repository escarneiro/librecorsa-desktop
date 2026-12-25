#include "render/spray_look.hpp"

#include "core/jsmath.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace lcd {

namespace {

std::array<float, 4> four(double x, double y, double z, double w = 0.0) {
    return {static_cast<float>(x), static_cast<float>(y), static_cast<float>(z), static_cast<float>(w)};
}

/// Smooth hills between numbers drawn by chance, this many across the picture
class Hills {
public:
    Hills(int across, std::uint32_t chance)
        : across_(across), heights_(static_cast<std::size_t>(across) * static_cast<std::size_t>(across)) {
        for (double& height : heights_) {
            chance = (chance ^ (chance >> 15U)) * 0x2c1b3c6dU + 0x6d2b79f5U;
            // In single precision, as the web keeps them
            height = static_cast<float>((chance & 0xffffU) / 65535.0);
        }
    }

    double at(int x, int y) const {
        const double fx = static_cast<double>(x) / kWisps * across_;
        const double fy = static_cast<double>(y) / kWisps * across_;
        const int i = static_cast<int>(fx);
        const int j = static_cast<int>(fy);
        const double sx = smoothStep(fx - i, 0.0, 1.0);
        const double sy = smoothStep(fy - j, 0.0, 1.0);
        return mix(mix(height(i, j), height(i + 1, j), sx), mix(height(i, j + 1), height(i + 1, j + 1), sx),
                   sy);
    }

private:
    double height(int i, int j) const {
        return heights_[static_cast<std::size_t>(j % across_ * across_ + i % across_)];
    }

    int across_;
    std::vector<double> heights_;
};

} // namespace

SprayFrame sprayFrame(const RainScene& scene, const Camera& camera, float aspect, const Daylight& light,
                      bool fine) {
    const double day = clamp(scene.day, 0.0, 1.0);
    const double sky = 0.012 + 0.24 * day;
    const double sun = 0.5 * clamp(scene.sun, 0.0, 1.0);
    const double glow = 0.3 * (1.0 - 0.6 * day);
    const auto axis = [](const Vec3& v, double w) { return four(v[0], v[1], v[2], w); };
    SprayFrame out{};
    out.toPicture = camera.viewProjection(aspect);
    out.right = axis(camera.axes.right, 1.0 - 0.95 * clamp(day * 2.0, 0.0, 1.0));
    out.up = axis(camera.axes.up, fine ? 1.0 : 0.0);
    out.eye = axis(camera.position, 0.0);
    out.around = four(sky, sky, sky);
    out.toSun = scene.toSun;
    out.sun = four(sun, 0.95 * sun, 0.85 * sun);
    out.glow = four(glow, 0.06 * glow, 0.025 * glow);
    out.haze = light.haze;
    for (std::size_t i = 0; i < std::min(scene.beams.size(), kMostRainBeams); i++) {
        const RoadBeam& beam = scene.beams[i];
        out.beamAt[i] = four(beam.at.x, beam.at.y, beam.at.z, beam.range);
        out.beamAim[i] = four(beam.aim.x, beam.aim.y, beam.aim.z, clamp(beam.strength / 450.0, 0.0, 1.5));
    }
    return out;
}

std::vector<std::uint8_t> sprayWisps() {
    const Hills coarse(6, 0x9e3779b9U);
    const Hills fine(16, 0x85ebca6bU);
    std::vector<std::uint8_t> out;
    for (int y = 0; y < kWisps; y++)
        for (int x = 0; x < kWisps; x++)
            out.push_back(static_cast<std::uint8_t>(
                js::round(255.0 * (0.62 * coarse.at(x, y) + 0.38 * fine.at(x, y)))));
    return out;
}

} // namespace lcd
