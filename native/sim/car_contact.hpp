#pragma once

#include "core/quaternion.hpp"
#include "sim/car_data.hpp"
#include "sim/ground.hpp"

#include <array>
#include <optional>
#include <span>

/// Two cars that touch, as boxes seen from above (the web's `contact-box.ts` and
/// `resolveCarToCarObbCollision` in `track-evolution.ts`)
namespace lcd {

/// A car's, around its middle from side to side
struct ContactBox {
    // m
    double halfLength = 2.5;
    double halfWidth = 0.975;
    /// Its centre from the car's centre of mass, + ahead
    double ahead = 0.0;

    /// The farthest it gets from the centre of mass
    double reach() const;
};

/// Around a car's outline (`carOutline`); without any, that of a car of unknown size
ContactBox boxAround(std::span<const GroundPoint> outline);
/// As the car's data has it: around its body and wheels, or of unknown size without the body's plan
/// @param tyres those it is built on
ContactBox contactBoxOf(const CarData& car, const Compound& tyres);

/// Where a car points on the ground, one long
GroundPoint noseOf(const Quaternion& turn);

struct ContactBody {
    // Of the centre of mass on the ground plane, and how high (m)
    GroundPoint at;
    double height = 0.0;
    /// Where its nose points, one long
    GroundPoint forward{0.0, 1.0};
    /// m/s
    GroundPoint velocity;
    /// rad/s, + to the left
    double turning = 0.0;
    /// kg, and kg m² about the upright axis
    double mass = 0.0;
    double yawInertia = 0.0;
    ContactBox box;
};

/// What a contact does to one of the two, all at once
struct Shove {
    /// m
    GroundPoint move;
    /// m/s
    GroundPoint velocity;
    /// rad/s, + to the left
    double turning = 0.0;
};

struct CarContact {
    /// How far the boxes are inside each other (m)
    double depth = 0.0;
    /// From the first to the second, one long
    GroundPoint normal;
    /// How fast they closed on each other there (m/s); 0 when they were parting already
    double speed = 0.0;
    GroundPoint at;
    std::array<Shove, 2> shoves;
};

/// Nothing if they don't touch. As if nothing else held either: the tyres have their say in the steps that
/// follow
/// @param bounce the share of the closing speed that they part with
/// @param friction of the bodies
std::optional<CarContact> contactOf(const ContactBody& a, const ContactBody& b, double bounce = 0.22,
                                    double friction = 0.28);

/// A shove cut down to what one contact may do: 0.25 m, and by how hard they hit
/// @param speed `CarContact::speed`
Shove heldBack(const Shove& shove, double speed);

} // namespace lcd
