#pragma once

#include <array>
#include <cstddef>

/// Physics V4's flat spots (upstream's `v4/flat_spot_v4.rs`): the tread's radius lost in 64 bins round the
/// circumference. A locked wheel scrubs the bins under its patch by the patch's sliding work, capped smoothly
/// at 2.8 mm; rolling on, the profile is read through the patch (the radius the road sees, its rate, and how
/// squarely the deepest bin sits under the patch).
namespace lcd::v4 {

inline constexpr std::size_t kFlatBins = 64;
inline constexpr double kFlatSpotDeepest = 0.0028;

struct FlatSpotSample {
    double radiusDrop = 0.0;
    double radiusDropRate = 0.0;
    double chordAlignment = 0.0;
};

/// The wheel's phase as a place in [0, 64)
double binPosition(double rotation);

struct FlatSpot {
    std::array<double, kFlatBins> drop{};
    double deepest = 0.0;

    void clear();
    /// The deepest bin against 2.8 mm (0..1)
    double severity() const;
    /// Scrubs the bins under the patch over `dt` if the wheel is locked
    void abrade(double rotation, double omega, double r, double vx, double kappa, double patchPower, double a,
                double wearScale, double dt);
    FlatSpotSample sample(double rotation, double omega, double r, double a) const;
    /// The deepest bin's centre (rad)
    double peakPhase() const;
};

} // namespace lcd::v4
