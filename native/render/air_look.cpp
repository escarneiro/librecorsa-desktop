#include "render/air_look.hpp"

#include "core/jsmath.hpp"

namespace lcd {

namespace {

/// Brings the air's light to this scene's exposure
constexpr double kBrightness = 6.5;

/// How dark and grey rain makes it
double gloom(const SkyMoment& m) {
    return m.rain * (0.75 + 0.25 * m.cloud);
}

std::array<float, 4> toSun(const SkyMoment& m, double brightness) {
    std::array<float, 4> out = sunPlace(m);
    out[3] = static_cast<float>(brightness);
    return out;
}

} // namespace

AirLook airLook(const SkyMoment& m, double height, bool withClouds) {
    const double dark = gloom(m);
    const double night = nightShare(m.elevation);
    AirLook out{};
    out.toSun = toSun(m, kBrightness * (1.0 - 0.35 * dark));
    // The tables end at the ground, and some circuits go lower than their start
    out.height = static_cast<float>(js::max(height, 0.0) / 1000.0);
    out.veil = static_cast<float>(withClouds ? 0.3 * smoothStep(m.cloud, 0.85, 1.0) + 0.4 * m.rain
                                             : m.cloud * (0.75 + 0.25 * m.rain));
    out.deck = static_cast<float>(smoothStep(dark, 0.0, 0.35));
    out.deckLight = static_cast<float>(kBrightness * (1.0 - 0.45 * dark));
    out.night = static_cast<float>(night * (1.0 - 0.5 * dark));
    out.stars = static_cast<float>(starShare(m));
    out.sunDisc = static_cast<float>(1.0 - smoothStep(m.cloud, 0.55, 0.9));
    return out;
}

AirLook airAround(const SkyMoment& m) {
    AirLook out = airLook(m, 0.0);
    out.toSun[3] = static_cast<float>(kBrightness);
    out.stars = 0.0F;
    out.sunDisc = 0.0F;
    return out;
}

HazeLook hazeLook(const SkyMoment& m, double height) {
    const double dark = gloom(m);
    HazeLook out{};
    out.toSun = toSun(m, kBrightness * (1.0 - 0.4 * dark));
    out.height = static_cast<float>(height / 1000.0);
    out.strength = static_cast<float>(0.85 * (1.0 - 0.55 * m.rain));
    out.grey = static_cast<float>(js::min(1.0, 0.65 * dark + 0.25 * smoothStep(m.cloud, 0.8, 1.0)));
    return out;
}

} // namespace lcd
