#pragma once

#include "sim/ground.hpp"

namespace lcd {

/// Where a tyre touches the ground
struct ContactPatch {
    /// Its middle, level
    GroundPoint middle;
    /// No ground above this height counts
    double from = 0.0;
    /// Where the wheel points: level, one metre long
    GroundPoint heading{0.0, 1.0};
    double halfLength = 0.0;
    double halfWidth = 0.0;
    /// The tyre's, without load
    double radius = 0.0;
    /// Rise over run that the normal may have
    double steepest = 0.0;
};

/// The ground as a tyre feels it through its whole contact patch: the height it rides at, and the slope of
/// what holds it up. It spans holes and gaps smaller than the patch, and meets a step before its middle does.
/// The surface and grip are those in the middle. False, and `hit` as it was, without ground there.
bool groundUnder(const ContactPatch& patch, Ground& ground, GroundHit& hit);

} // namespace lcd
