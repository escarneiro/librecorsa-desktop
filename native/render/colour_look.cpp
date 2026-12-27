#include "render/colour_look.hpp"

#include "core/jsmath.hpp"

namespace lcd {

namespace {

struct Look {
    double warmth;
    double tint;
    double saturation;
    double lift;
    std::array<double, 3> shadows;
    std::array<double, 3> highlights;
};

constexpr Look kOvercast{-0.012, 0.0, -0.05, 0.008, {}, {-0.004, 0.0, 0.006}};
constexpr Look kRain{-0.013, -0.003, -0.07, 0.006, {-0.004, 0.003, 0.007}, {0.0, 0.002, 0.006}};
constexpr Look kDusk{0.012, 0.0, 0.03, 0.0, {-0.006, 0.002, 0.01}, {0.016, 0.006, -0.01}};
constexpr Look kNight{-0.01, 0.0, -0.06, 0.0, {-0.004, 0.002, 0.014}, {0.01, 0.004, -0.004}};

} // namespace

ColourLook colourLook(const SkyMoment& moment) {
    const double night = clamp(nightShare(moment.elevation), 0.0, 1.0);
    const double rain = smoothStep(moment.rain, 0.05, 0.6);
    // Rain has the cloud's grey already
    const double overcast = smoothStep(moment.cloud, 0.45, 0.95) * (1.0 - rain);
    // From just under the horizon to 14 degrees up
    const double dusk = smoothStep(moment.elevation, -5.0, 1.0) *
                        (1.0 - smoothStep(moment.elevation, 5.0, 14.0)) * (1.0 - night) *
                        (1.0 - 0.7 * js::max(overcast, rain));
    ColourLook out;
    const auto add = [&out](const Look& look, double share) {
        out.warmth += static_cast<float>(look.warmth * share);
        out.tint += static_cast<float>(look.tint * share);
        out.saturation += static_cast<float>(look.saturation * share);
        out.lift += static_cast<float>(look.lift * share);
        for (std::size_t i = 0; i < 3; i++) {
            out.shadows[i] += static_cast<float>(look.shadows[i] * share);
            out.highlights[i] += static_cast<float>(look.highlights[i] * share);
        }
    };
    add(kRain, rain);
    add(kOvercast, overcast);
    add(kDusk, dusk);
    add(kNight, night);
    return out;
}

} // namespace lcd
