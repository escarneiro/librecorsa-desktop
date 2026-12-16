#include "sim/track_ground.hpp"

#include "core/jsmath.hpp"

#include <cmath>
#include <numbers>

namespace lcd {

namespace {

/// `outwards` is in metres from the road's edge
Surface surfaceAt(const TrackSample& sample, bool left, double outwards) {
    const auto side = [left](const auto& sides) { return left ? sides.left : sides.right; };
    if (side(sample.kerb) && outwards > kKerbStart && outwards < kKerbEnd)
        return Surface::Kerb;
    if (outwards <= 0.0)
        return Surface::Road;
    if (outwards < side(sample.runoff))
        return Surface::Runoff;
    return outwards < side(sample.runoff) + side(sample.gravel) ? Surface::Gravel : Surface::Grass;
}

/// The length of a vector on the level plane, to divide by
double levelLength(const Vector3& v) {
    const double size = js::hypot(v.x, v.z);
    return size > 0.0 ? size : 1.0;
}

} // namespace

bool TrackGround::at(GroundPoint place, double from, GroundHit& hit) {
    const Track::Projection on = track_.project(place.x, place.z, last_);
    last_ = on.s;
    const TrackSample& sample = on.sample;
    const double height = roadHeight(sample, on.lateral);
    if (height > from)
        return false;

    // The slope across is that of the heights half a metre either way; the one along is the road's
    constexpr double step = 0.5;
    const double across =
        (roadHeight(sample, on.lateral + step) - roadHeight(sample, on.lateral - step)) / (2.0 * step);
    const double along = sample.slopeSin / std::sqrt(js::max(1e-6, 1.0 - sample.slopeSin * sample.slopeSin));
    const double right = levelLength(sample.binormal);
    const double ahead = levelLength(sample.tangent);
    const double slopeX = (across * sample.binormal.x) / right + (along * sample.tangent.x) / ahead;
    const double slopeZ = (across * sample.binormal.z) / right + (along * sample.tangent.z) / ahead;
    const double size = js::hypot(slopeX, 1.0, slopeZ);

    const double outwards = std::abs(on.lateral) - sample.width / 2.0;
    const Surface surface = surfaceAt(sample, on.lateral < 0.0, outwards);
    const SurfaceTraits& traits = track_.data().surfaces[surface];
    hit = {.height = height,
           .normal = {-slopeX / size, 1.0 / size, -slopeZ / size},
           .surface = surface,
           .grip = traits.grip,
           .traits = traits};
    if (surface == Surface::Kerb) {
        const double share = js::min(1.0, js::max(0.0, (outwards - kKerbStart) / (kKerbEnd - kKerbStart)));
        hit.height += kerbHeight(outwards) + bumpAt(traits, on.s, js::sin(std::numbers::pi * share));
    } else if (surface == Surface::Gravel || surface == Surface::Grass) {
        hit.height += bumpAt(traits, on.s, 1.0);
    }
    return true;
}

} // namespace lcd
