#include "sim/road_texture.hpp"

#include "core/jsmath.hpp"

#include <array>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <span>

namespace lcd {

namespace {

/// Concrete slabs in a level rectangle, which fades in at its sides. Metres and radians.
struct SlabArea {
    GroundPoint centre;
    double halfX;
    double halfZ;
    double fade;
    /// Times the ordinary waves
    double roughness;
    /// Of the slabs' rows
    double angle;
    double length;
    double width;
    /// How far slabs have settled, and how deep the joints between them are, and half of how wide
    double settled;
    double jointDepth;
    double jointWidth;
};

} // namespace

struct RoadRoughness {
    /// Times the ordinary waves
    double everywhere;
    std::array<SlabArea, 2> slabs;
};

namespace {

constexpr double kPi = std::numbers::pi;

/// Once an airfield of the 1940s: turns 1 and 17 still run over its concrete
constexpr RoadRoughness kSebring{.everywhere = 1.5,
                                 .slabs = {{{.centre = {265.0, 205.0},
                                             .halfX = 130.0,
                                             .halfZ = 100.0,
                                             .fade = 22.0,
                                             .roughness = 2.8,
                                             .angle = 0.14,
                                             .length = 7.62,
                                             .width = 6.1,
                                             .settled = 0.0065,
                                             .jointDepth = 0.0038,
                                             .jointWidth = 0.18},
                                            {.centre = {-425.0, 390.0},
                                             .halfX = 145.0,
                                             .halfZ = 135.0,
                                             .fade = 24.0,
                                             .roughness = 3.4,
                                             .angle = -0.18,
                                             .length = 7.62,
                                             .width = 6.1,
                                             .settled = 0.009,
                                             .jointDepth = 0.0052,
                                             .jointWidth = 0.18}}}};

// The waves: ISO 8608's spectrum at 0.1 cycles/m (m³), and the range of their lengths
constexpr double kReferenceFrequency = 0.1;
constexpr double kReferenceSpectrum = 4e-6;
constexpr double kLongest = 5.0;
constexpr double kShortest = 0.2;
constexpr std::size_t kWaves = 6;

struct Wave {
    /// rad/m, along itself and along x and z
    double number;
    double x;
    double z;
    double height;
    double phase;
};

std::array<Wave, kWaves> makeWaves() {
    std::array<Wave, kWaves> waves{};
    const double golden = kPi * (3.0 - std::sqrt(5.0));
    const double ratio = js::pow(kLongest / kShortest, 1.0 / static_cast<double>(kWaves - 1));
    const double halfBand = std::sqrt(ratio);
    for (std::size_t i = 0; i < kWaves; i++) {
        const double at = static_cast<double>(i);
        const double frequency = 1.0 / (kLongest / js::pow(ratio, at));
        const double band = frequency * (halfBand - 1.0 / halfBand);
        const double spectrum = kReferenceSpectrum * js::pow(kReferenceFrequency / frequency, 2.0);
        const double number = 2.0 * kPi * frequency;
        const double heading = (at + 0.5) * golden;
        waves[i] = {.number = number,
                    .x = number * js::cos(heading),
                    .z = number * js::sin(heading),
                    .height = std::sqrt(2.0 * spectrum * band),
                    .phase = 2.0 * kPi * std::fmod(at * std::numbers::sqrt2, 1.0)};
    }
    return waves;
}

// Tables with straight lines between their points, as the web version has them
constexpr std::size_t kSineSteps = 4096;
constexpr std::size_t kSmoothingSteps = 1024;
constexpr double kSmoothingEnd = 12.0;

struct Tables {
    std::array<Wave, kWaves> waves = makeWaves();
    std::array<double, kSineSteps + 1> sine{};
    /// sin(x) / x
    std::array<double, kSmoothingSteps + 2> smoothing{};

    Tables() {
        for (std::size_t i = 0; i < sine.size(); i++)
            sine[i] = js::sin((static_cast<double>(i) * 2.0 * kPi) / static_cast<double>(kSineSteps));
        for (std::size_t i = 0; i < smoothing.size(); i++) {
            const double x = (static_cast<double>(i) * kSmoothingEnd) / static_cast<double>(kSmoothingSteps);
            smoothing[i] = x > 0.0 ? js::sin(x) / x : 1.0;
        }
    }

    double sineAt(std::size_t index, double past) const {
        return sine[index] + (sine[index + 1] - sine[index]) * past;
    }
    double smoothingAt(double x) const {
        if (!(x < kSmoothingEnd))
            return js::sin(x) / x;
        const double place = (x * static_cast<double>(kSmoothingSteps)) / kSmoothingEnd;
        const auto i = static_cast<std::size_t>(place);
        return smoothing[i] + (smoothing[i + 1] - smoothing[i]) * (place - static_cast<double>(i));
    }
};

const Tables& tables() {
    static const Tables made;
    return made;
}

/// A whole number as JavaScript's bit operations take it
std::uint32_t bitsOf(double whole) {
    return std::abs(whole) < 9e15 ? static_cast<std::uint32_t>(static_cast<std::int64_t>(whole)) : 0U;
}

/// How far a slab has settled, from -1 to 1
double settledAt(double row, double place) {
    std::uint32_t n = bitsOf(row) * 374761393U + bitsOf(place) * 668265263U;
    n = (n ^ (n >> 13U)) * 1274126177U;
    n = n ^ (n >> 16U);
    return n / 2147483647.5 - 1.0;
}

double ease(double t) {
    return t * t * t * (t * (t * 6.0 - 15.0) + 10.0);
}
double easeSlope(double t) {
    return 30.0 * t * t * (t - 1.0) * (t - 1.0);
}

/// How much of the slabs counts at a place
RoadBump shareOf(const SlabArea& area, GroundPoint place) {
    const double x = place.x - area.centre.x;
    const double z = place.z - area.centre.z;
    if (!(std::abs(x) < area.halfX) || !(std::abs(z) < area.halfZ))
        return {};
    const double perMetre = 1.0 / js::max(1e-3, area.fade);
    const auto side = [&](double at, double half) {
        const double inside = half - std::abs(at);
        if (!(inside < area.fade))
            return std::array{1.0, 0.0};
        const double t = inside * perMetre;
        return std::array{ease(t), (at >= 0.0 ? -1.0 : 1.0) * easeSlope(t) * perMetre};
    };
    const auto [shareX, slopeX] = side(x, area.halfX);
    const auto [shareZ, slopeZ] = side(z, area.halfZ);
    return {shareX * shareZ, slopeX * shareZ, shareX * slopeZ};
}

RoadBump slabsAt(const SlabArea& area, GroundPoint place, double patch) {
    const double cosine = js::cos(area.angle);
    const double sine = js::sin(area.angle);
    const double x = place.x - area.centre.x;
    const double z = place.z - area.centre.z;
    const double u = x * cosine + z * sine;
    const double v = -x * sine + z * cosine;

    const double perLength = 1.0 / area.length;
    const double perWidth = 1.0 / area.width;
    const double row = std::floor(u * perLength);
    const double column = std::floor(v * perWidth);
    const double alongU = u * perLength - row;
    const double alongV = v * perWidth - column;

    const double h00 = settledAt(row, column);
    const double h10 = settledAt(row + 1.0, column);
    const double h01 = settledAt(row, column + 1.0);
    const double h11 = settledAt(row + 1.0, column + 1.0);
    const double easedU = ease(alongU);
    const double easedV = ease(alongV);
    const double near = h00 + (h10 - h00) * easedU;
    const double far = h01 + (h11 - h01) * easedU;
    double height = area.settled * (near + (far - near) * easedV);
    double slopeU = area.settled *
                    (((h10 - h00) + ((h11 - h01) - (h10 - h00)) * easedV) * (easeSlope(alongU) * perLength));
    double slopeV = area.settled * ((far - near) * (easeSlope(alongV) * perWidth));

    // The joints, as dips that the contact patch smooths
    const double width = area.jointWidth;
    const double depth = area.jointDepth * (1.0 / std::sqrt(1.0 + (patch / width) * (patch / width)));
    const double perSquare = 0.5 / (width * width);
    const double fromU = (alongU < 0.5 ? alongU : alongU - 1.0) * area.length;
    if (std::abs(fromU) < width * 4.0) {
        const double e = js::exp(-fromU * fromU * perSquare);
        // One slab stands a little higher than the other
        const double lip = 0.35 * (fromU / width);
        height += depth * (-1.0 + lip) * e;
        slopeU += depth * (0.35 / width - (-1.0 + lip) * (fromU / (width * width))) * e;
    }
    const double fromV = (alongV < 0.5 ? alongV : alongV - 1.0) * area.width;
    if (std::abs(fromV) < width * 4.0) {
        const double e = js::exp(-fromV * fromV * perSquare);
        const double shallower = 0.55 * depth;
        height += -shallower * e;
        slopeV += shallower * (fromV / (width * width)) * e;
    }
    return {height, slopeU * cosine - slopeV * sine, slopeU * sine + slopeV * cosine};
}

} // namespace

const RoadRoughness* roadRoughness(std::string_view track) {
    return track == "sebring" ? &kSebring : nullptr;
}

RoadBump roadBump(GroundPoint place, double patchHalfLength, const RoadRoughness* roughness) {
    const Tables& table = tables();
    const double patch = patchHalfLength > 0.0 ? patchHalfLength : 0.0;
    RoadBump bump;
    for (const Wave& wave : table.waves) {
        const double height = wave.height * table.smoothingAt(wave.number * patch);
        const double at = (wave.x * place.x + wave.z * place.z + wave.phase) *
                          (static_cast<double>(kSineSteps) / (2.0 * kPi));
        const double whole = std::floor(at);
        const double past = at - whole;
        const std::size_t index = bitsOf(whole) & (kSineSteps - 1);
        bump.height += height * table.sineAt(index, past);
        const double slope = height * table.sineAt((index + kSineSteps / 4) & (kSineSteps - 1), past);
        bump.slopeX += slope * wave.x;
        bump.slopeZ += slope * wave.z;
    }
    if (roughness == nullptr)
        return bump;

    RoadBump rough{roughness->everywhere, 0.0, 0.0};
    RoadBump slabs;
    for (const SlabArea& area : roughness->slabs) {
        const RoadBump share = shareOf(area, place);
        if (share.height <= 0.0)
            continue;
        const double more = area.roughness - roughness->everywhere;
        rough.height += share.height * more;
        rough.slopeX += share.slopeX * more;
        rough.slopeZ += share.slopeZ * more;
        const RoadBump slab = slabsAt(area, place, patch);
        slabs.height += share.height * slab.height;
        slabs.slopeX += share.height * slab.slopeX + share.slopeX * slab.height;
        slabs.slopeZ += share.height * slab.slopeZ + share.slopeZ * slab.height;
    }
    return {bump.height * rough.height + slabs.height,
            bump.slopeX * rough.height + bump.height * rough.slopeX + slabs.slopeX,
            bump.slopeZ * rough.height + bump.height * rough.slopeZ + slabs.slopeZ};
}

} // namespace lcd
