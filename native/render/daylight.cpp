#include "render/daylight.hpp"

#include <cmath>
#include <numbers>

namespace lcd {

namespace {

constexpr float kRadians = std::numbers::pi_v<float> / 180.0F;
constexpr float kElevation = 14.0F * kRadians;
/// From +z towards +x
constexpr float kAzimuth = 127.0F * kRadians;

std::array<float, 4> light(float red, float green, float blue, float strength) {
    return {red * strength, green * strength, blue * strength, 0.0F};
}

} // namespace

Daylight goldenHour() {
    Daylight out{};
    out.toSun = {std::cos(kElevation) * std::sin(kAzimuth), std::sin(kElevation),
                 std::cos(kElevation) * std::cos(kAzimuth), 0.0F};
    out.sun = light(1.0F, 0.83077F, 0.672443F, 5.0F);
    out.fromAbove = light(0.455825F, 0.686515F, 1.139908F, 0.13F);
    out.fromBelow = light(0.154983F, 0.140837F, 0.051493F, 0.13F);
    out.haze = {0.806952F, 0.564712F, 0.351533F, 0.00035F};
    out.exposure = 1.15F;
    return out;
}

double sunElevationDeg(const Daylight& light) {
    return std::asin(double{light.toSun[1]}) * 180.0 / std::numbers::pi;
}

} // namespace lcd
