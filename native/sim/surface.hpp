#pragma once

#include <array>
#include <cstddef>
#include <limits>
#include <optional>
#include <string_view>

namespace lcd {

enum class Surface { Road, Kerb, Sausage, Runoff, PitLane, Grass, Gravel };
inline constexpr std::size_t kSurfaces = 7;

/// Each kind's name in the web's files (`TrackSurfaceKind`), in the order of `Surface`
inline constexpr std::array<std::string_view, kSurfaces> kSurfaceNames{"road",    "kerb",  "sausage", "runoff",
                                                                       "pitlane", "grass", "gravel"};

/// The kind a file names, if it is one
inline std::optional<Surface> surfaceNamed(std::string_view name) {
    for (std::size_t i = 0; i < kSurfaces; i++)
        if (kSurfaceNames[i] == name)
            return static_cast<Surface>(i);
    return std::nullopt;
}

/// What a kind of ground does to a tyre
struct SurfaceTraits {
    /// Times the tyre's grip, dry
    double grip = 1.0;
    /// Times that again when soaked, next to asphalt in the same water
    double wetGrip = 1.0;
    /// Drag for each newton of load, as the tyre ploughs through it
    double drag = 0.0;
    /// Its bumps: how high (m), and how long along it. A wave, `bumpHeight` either way, or with `bumpRise`
    /// above 0 a row of blocks that climb for that share of their length and come down over the rest.
    double bumpHeight = 0.0;
    double bumpLength = 0.0;
    double bumpRise = 0.0;
    /// How much the steering wheel and the sound shake on it
    double rumble = 0.0;
    /// Within the track limits
    bool onTrack = false;
    /// Metres that a kerb may stand over the ground under it; a tyre rides no higher than that
    double highest = std::numeric_limits<double>::infinity();

    friend bool operator==(const SurfaceTraits&, const SurfaceTraits&) = default;
};

/// The traits of each kind of ground. A circuit may have its own.
struct SurfaceTable {
    std::array<SurfaceTraits, kSurfaces> kinds;

    const SurfaceTraits& operator[](Surface kind) const { return kinds[static_cast<std::size_t>(kind)]; }
    SurfaceTraits& operator[](Surface kind) { return kinds[static_cast<std::size_t>(kind)]; }
};

inline constexpr SurfaceTable kUsualSurfaces{{{
    // Road
    {.onTrack = true},
    // Kerb: painted concrete, slippery when wet
    {.grip = 0.96,
     .wetGrip = 0.72,
     .drag = 0.002,
     .bumpHeight = 0.002,
     .bumpLength = 0.65,
     .rumble = 1.0,
     .onTrack = true},
    // Sausage: the tall kind of kerb
    {.grip = 0.85, .wetGrip = 0.7, .drag = 0.01, .rumble = 1.0},
    // Runoff: paved, and dusty. Its paint and artificial grass are slick when wet.
    {.grip = 0.92, .wetGrip = 0.75, .rumble = 0.15},
    // PitLane
    {.grip = 0.97, .wetGrip = 0.95},
    // Grass
    {.grip = 0.6, .wetGrip = 0.55, .drag = 0.04, .bumpHeight = 0.01, .bumpLength = 2.4, .rumble = 0.5},
    // Gravel: the car ploughs in
    {.grip = 0.45, .wetGrip = 0.9, .drag = 0.5, .bumpHeight = 0.008, .bumpLength = 1.1, .rumble = 0.8},
}}};

/// The drag (N) of loose ground on a tyre with this load, against the way its contact patch moves over the
/// ground at `speed`. None at a standstill, the most at 20 to 22 m/s; faster, the tyre skims over the top.
double ploughDrag(const SurfaceTraits& surface, double load, double speed);

/// Where a kerb starts and ends, in metres outwards from the road's edge
inline constexpr double kKerbStart = -0.3;
inline constexpr double kKerbEnd = 1.35;
/// The height of a kerb over the road, `outwards` from the road's edge
double kerbHeight(double outwards);

/// How far the surface's bumps stand out, `along` metres along it. `fade` is 0 to 1: they grow from nothing
/// at its sides. `exact` for physics V4's sine (`core/exact_math`).
double bumpAt(const SurfaceTraits& surface, double along, double fade, bool exact = false);

} // namespace lcd
