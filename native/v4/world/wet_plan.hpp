#pragma once

// What water on the road leaves of the limits a V4 computer car plans on (lc-ai's `wet_plan.rs`): its
// measured dry g-g-v table times the grip its tyres have on that water against the grip of the slicks the
// table was measured on, speed by speed, from the V4 tyre's own water model; the weaker axle's. How much of
// it a driver uses (`drivenShare`), the water it feels (`WaterWatch`, in 28 levels), and its tread rubber's
// grip at its temperature on the water it is on (`rubberGrip`).
#include "v4/car_config.hpp"
#include "v4/world/planner.hpp"

#include <cstdint>
#include <memory>
#include <optional>

namespace lcd::v4 {

class VehiclePhysics;

/// `WetShare::of`: what `waterMm` leaves of `table`'s grip to a car on its tyres worn `wear` (0 to 1)
WetShare wetShareOf(const VehiclePhysics& v, const GgvTable& table, double waterMm, double wear);

/// A wet plan's key: the water's level, the compound and its wear in quarters
struct WetKey {
    std::uint8_t level = 0;
    PhysicsTyreCompound compound{};
    std::uint8_t wornQuarters = 0;

    double waterMm() const;
    double wear() const { return 0.25 * static_cast<double>(wornQuarters); }
    /// How many levels from `other`, when only the water differs
    std::optional<std::uint8_t> levelsFrom(const WetKey& other) const;
    /// `dry`'s limits on this water, a driver using at most `most` of its grip
    CarLimits limits(const VehiclePhysics& v, const CarLimits& dry, double most) const;
    bool operator==(const WetKey&) const = default;
};

/// The water a car feels, eased (up in 4 s, down in 40 s), and the wet plan it was given
struct WaterWatch {
    std::optional<double> feltMm;
    std::optional<WetKey> on;
    std::shared_ptr<const DrivePlan> given;
    /// The key of the water now; none on a dry road with dry tyres
    std::optional<WetKey> look(const VehiclePhysics& v, double dt);
};

/// The tread rubber's grip at its temperature on the water it is on, the weaker axle's (at most 1)
double rubberGrip(const VehiclePhysics& v);

} // namespace lcd::v4
