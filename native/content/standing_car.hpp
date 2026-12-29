#pragma once

#include "content/car_rig.hpp"
#include "content/car_wheels.hpp"
#include "core/quaternion.hpp"
#include "sim/car_pose.hpp"
#include "sim/ground.hpp"

namespace lcd {

/// A car put down somewhere, still and with its wheels straight, its tyres on the ground there. Its
/// CarShape::middle is 0: it stands at its model's origin
/// @param at of the model's origin, on the ground
/// @param middle otherwise where the model's origin is ahead of `at` (m), and the car's CarShape::middle
CarPose standingCar(const CarRig& rig, const CarWheels& wheels, const Vector3& at, const Quaternion& turn,
                    Ground& ground, double middle = 0.0);

/// The same car so far down that nobody sees it
CarPose outOfSight(CarPose car);

} // namespace lcd
