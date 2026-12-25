#include "content/cabin.hpp"

#include <algorithm>
#include <cmath>

namespace lcd {

namespace {

/// Around the driver's eye (m)
struct Around {
    Vector3 usualEye;
    /// Of the car's middle
    double halfWidth;
    double below;
    double above;
    double behind;
    /// To the windscreen's foot, and to its upper edge
    double ahead;
    double aheadAbove;
};

constexpr Around kGt3{{0.4, 0.95, -0.58}, 0.78, 0.85, 0.34, 0.82, 0.96, 0.48};
constexpr Around kPrototype{{0.22, 0.82, -0.25}, 0.68, 0.72, 0.28, 0.76, 0.88, 0.38};
constexpr Around kStock{{0.36, 0.98, -0.52}, 0.76, 0.88, 0.36, 0.9, 1.0, 0.5};
constexpr Around kClassic{{0.35, 0.92, -0.48}, 0.74, 0.82, 0.34, 0.82, 0.98, 0.5};
constexpr Around kRoad{{0.36, 1.05, -0.45}, 0.76, 0.92, 0.38, 0.95, 0.96, 0.48};

const Around& aroundIn(const std::string& carClass) {
    if (carClass == "hypercar" || carClass == "proto")
        return kPrototype;
    if (carClass == "stock")
        return kStock;
    if (carClass == "classic")
        return kClassic;
    if (carClass == "road")
        return kRoad;
    return kGt3;
}

/// The windscreen's foot is this far under the eye (m)
constexpr double kFoot = 0.16;
/// No windscreen is flatter or steeper than this lets it be (m)
constexpr double kLeastRake = 0.05;

} // namespace

std::optional<CabinRoom> cabinRoom(const std::string& carClass, const std::optional<Vector3>& eye) {
    if (carClass == "f1" || carClass == "fs")
        return std::nullopt;
    const Around& around = aroundIn(carClass);
    const Vector3 e = eye.value_or(around.usualEye);
    const double half = std::max(around.halfWidth, std::abs(e.x) + 0.36);
    CabinRoom out;
    out.low = {-half, std::max(0.08, e.y - around.below), e.z - around.behind};
    out.high = {half, e.y + around.above, e.z + around.ahead};
    const double foot = std::max(out.low.y, e.y - kFoot);
    const double up = std::max(kLeastRake, out.high.z - (e.z + around.aheadAbove));
    const double forwards = std::max(kLeastRake, out.high.y - foot);
    const double way = std::hypot(up, forwards);
    out.glass = {0.0, up / way, forwards / way};
    out.glassAt = out.glass.y * foot + out.glass.z * out.high.z;
    return out;
}

} // namespace lcd
