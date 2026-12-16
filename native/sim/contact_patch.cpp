#include "sim/contact_patch.hpp"

#include "core/jsmath.hpp"

#include <array>
#include <cmath>
#include <limits>

namespace lcd {

namespace {

/// How far under the tyre's height the ground still carries it (m): less than a kerb's slots are deep, more
/// than a smooth road's unevenness
constexpr double kTouch = 0.003;
/// The middle's own slope is that of the ground around it when they differ by no more than this
constexpr double kSameSlope = 0.05;

/// The smaller of two slopes that go the same way, else level
double gentler(double a, double b) {
    if (a > 0.0 && b > 0.0)
        return a < b ? a : b;
    if (a < 0.0 && b < 0.0)
        return a > b ? a : b;
    return 0.0;
}

/// Two opposite places of the patch, `half` each way from its middle. Heights are from the middle's.
struct Pair {
    double half;
    double first;
    double second;
    /// Of the road around the middle, and the rise of each place over that
    double slope = 0.0;
    double firstRise = 0.0;
    double secondRise = 0.0;

    Pair(double halfDistance, double middle, double firstHeight, double secondHeight) : half(halfDistance) {
        // Without ground on one side, the slope of the other side goes on
        first = !std::isnan(firstHeight)    ? firstHeight - middle
                : !std::isnan(secondHeight) ? middle - secondHeight
                                            : 0.0;
        second = !std::isnan(secondHeight) ? secondHeight - middle : -first;
        slope = gentler(first / half, -second / half);
    }

    /// `deepest` is how deep a hole counts at most
    void measureRises(double deepest) {
        firstRise = js::max(-deepest, first - slope * half);
        secondRise = js::max(-deepest, second + slope * half);
    }

    /// The slope of what holds the tyre, `lift` over the road at its middle. `slopeHolds` when, with neither
    /// place touching, the road's slope is still what the tyre lies on.
    double heldSlope(double lift, bool slopeHolds) const {
        const bool firstTouches = firstRise >= lift - kTouch;
        const bool secondTouches = secondRise >= lift - kTouch;
        if (firstTouches && secondTouches)
            return slope + (firstRise - secondRise) / (2.0 * half);
        if (firstTouches)
            return slope + (firstRise - lift) / half;
        if (secondTouches)
            return slope + (lift - secondRise) / half;
        return slopeHolds ? slope : 0.0;
    }
};

} // namespace

bool groundUnder(const ContactPatch& patch, Ground& ground, GroundHit& hit) {
    if (ground.smooth() || !(patch.halfLength > 0.0) || !(patch.halfWidth > 0.0))
        return ground.at(patch.middle, patch.from, hit);

    const auto [x, z] = patch.middle;
    const GroundPoint ahead = patch.heading;
    const GroundPoint left{ahead.z, -ahead.x};
    const double length = patch.halfLength;
    const double width = patch.halfWidth;
    const std::array<GroundPoint, 5> places{{
        {x, z},
        {x + ahead.x * length, z + ahead.z * length},
        {x - ahead.x * length, z - ahead.z * length},
        {x + left.x * width, z + left.z * width},
        {x - left.x * width, z - left.z * width},
    }};
    std::array<GroundHit, 5> hits;
    const unsigned found = ground.atEach(places, patch.from, hits, 1);
    if ((found & 1u) == 0)
        return false;
    hit = hits[0];
    const auto heightAt = [&](unsigned i) {
        return (found & (1u << i)) != 0 ? hits[i].height : std::numeric_limits<double>::quiet_NaN();
    };
    Pair along(length, hit.height, heightAt(1), heightAt(2));
    Pair across(width, hit.height, heightAt(3), heightAt(4));

    // How far the round tyre stands clear of level ground at the patch's ends
    const double reach = js::min(length, patch.radius);
    const double clearance = patch.radius - std::sqrt(patch.radius * patch.radius - reach * reach);
    along.measureRises(clearance);
    across.measureRises(clearance);

    const double lift = js::max(js::max(js::max(0.0, 0.5 * (along.firstRise + along.secondRise)),
                                        0.5 * (across.firstRise + across.secondRise)),
                                js::max(along.firstRise, along.secondRise) - clearance);
    hit.height = hit.height + lift;

    // The road's slope also holds when the tyre is off its middle, if the middle itself lies that way: in a
    // gutter, but not on the side of a slot
    const Vector3 own = hit.normal;
    const auto slopeHolds = [&](const Pair& pair, const GroundPoint& way) {
        return lift <= kTouch ||
               std::abs(own.x * way.x + own.z * way.z + pair.slope * own.y) <= kSameSlope * own.y;
    };
    const double slopeAlong = along.heldSlope(lift, slopeHolds(along, ahead));
    const double slopeAcross = across.heldSlope(lift, slopeHolds(across, left));
    double slopeX = slopeAlong * ahead.x + slopeAcross * left.x;
    double slopeZ = slopeAlong * ahead.z + slopeAcross * left.z;
    const double steepness = std::sqrt(slopeX * slopeX + slopeZ * slopeZ);
    if (steepness > patch.steepest) {
        slopeX *= patch.steepest / steepness;
        slopeZ *= patch.steepest / steepness;
    }
    const double up = 1.0 / std::sqrt(1.0 + slopeX * slopeX + slopeZ * slopeZ);
    hit.normal = {-slopeX * up, up, -slopeZ * up};
    return true;
}

} // namespace lcd
