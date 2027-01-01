#pragma once

#include "sim/other_physics.hpp"

#include <memory>

// Physics V4 driving the program's cars (`--physics v4`): a car registered as upstream's world registers it
// (`CarData::v4Registration`), spawned by `v4::spawnCar`, stepped with what the program's `Vehicle` holds
// (where the car is, the air and the road, the damage, the dials and the driver's hands), its state written
// back into `VehicleState` for everything else of the game. As the trial's bridge to upstream's Rust did
// (branch `trial/v4-physics`), in-process
namespace lcd::v4 {

/// None for a car without a registration, or one that V4 refuses (said on stderr). The others' cars (`player`
/// false) drive in less detail, as upstream's world drives them ("AI-lite": two substeps)
std::unique_ptr<OtherPhysics> v4PhysicsFor(const CarData& car, bool player = true);

} // namespace lcd::v4
