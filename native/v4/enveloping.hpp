#pragma once

#include "sim/ground.hpp"

#include <array>
#include <cstddef>

/// lc-track's `enveloping.rs`: a V4 tyre feels the ground at fifteen places of its patch, three strips of
/// five, and rides on the plane that fits them best; and `surfaces.rs`'s drag of a soft surface
namespace lcd::v4 {

inline constexpr std::array<double, 5> kEnvelopeStationWeights{0.10, 0.25, 0.30, 0.25, 0.10};
inline constexpr std::array<double, 5> kEnvelopeStations{-1.0, -0.5, 0.0, 0.5, 1.0};
inline constexpr std::size_t kEnvelopeStrips = 3;
inline constexpr std::size_t kEnvelopeSamples = kEnvelopeStrips * kEnvelopeStations.size();
inline constexpr double kPatchHalfLengthMinM = 0.06;
inline constexpr double kPatchHalfLengthMaxM = 0.18;
inline constexpr double kEnvelopeMaxSlope = 0.6;

/// Half the patch's length for a tyre of `radius` pressed in by `deflection`, within its bounds
double patchHalfLengthM(double radius, double deflection);

struct EnvelopedContact {
    GroundHit hit;
    double slopeEff = 0.0;
    double roadCamberEff = 0.0;
    std::array<double, 3> stripDz{};
    double kerbFraction = 0.0;
    unsigned hits = 0;
};

struct EnvelopingPatch {
    double halfLength = 0.0;
    double treadWidth = 0.0;

    static EnvelopingPatch forTyre(double radius, double deflection, double treadWidth);
    bool envelope(Ground& ground, double x, double z, double probeY, double fwdX, double fwdZ,
                  EnvelopedContact& out) const;
};

/// A soft surface's drag on a tyre (N)
double surfaceDragN(double rollingResistance, double fzN, double patchSpeedMs);

} // namespace lcd::v4
