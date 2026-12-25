#pragma once

#include "core/vector3.hpp"

#include <optional>
#include <string>

namespace lcd {

/// The room in a closed car where no rain falls (the web's `cockpitRainVolumeFor`, rain-fx.ts): a box in the
/// car's axes, cut off by a raked windscreen
struct CabinRoom {
    Vector3 low;
    Vector3 high;
    /// Outwards from the windscreen; a place is inside it if its product with this is at most `glassAt`
    Vector3 glass;
    double glassAt = 0.0;
};

/// @param carClass "gt3", "road" and so on
/// @param eye the driver's, in the car's axes; none to guess it by the class
/// @returns none for an open car
std::optional<CabinRoom> cabinRoom(const std::string& carClass, const std::optional<Vector3>& eye);

} // namespace lcd
