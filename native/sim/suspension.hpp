#pragma once

#include "core/vector3.hpp"

#include <vector>

namespace lcd {

/// Where one wheel's links are fixed, from the wheel's centre with the car at rest (m): x towards the car's
/// middle, y up, z forward. The same for the left and the right wheel.
struct SuspensionPoints {
    // On the body
    Vector3 upperFront;
    Vector3 upperRear;
    Vector3 lowerFront;
    Vector3 lowerRear;
    // The ball joints of the part that carries the wheel. The line through both is the kingpin, about which
    // the wheel steers.
    Vector3 upperBall;
    Vector3 lowerBall;
    /// The inner end of the tie rod, on the steering rack. On a rear wheel, of the link that holds its toe.
    Vector3 rackEnd;
    /// And its outer end
    Vector3 steeringArm;
    /// A MacPherson strut: `upperBall` is fixed to the body and the strut slides towards it. There is no
    /// upper wishbone, and `upperFront` and `upperRear` aren't used.
    bool strut = false;
    /// How much the leverage of spring and damper grows with travel (per m)
    double leverageGrowth = 0.0;

    bool operator==(const SuspensionPoints&) const = default;
};

/// How a wheel stands, for its travel and the rack's place
struct WheelStance {
    // Of the kingpin (rad)
    double inclination = 0.0;
    double caster = 0.0;
    /// Gained from travel and steering (rad): negative with the wheel's top inwards
    double camber = 0.0;
    /// rad, positive to the left. Each wheel has its own, from the steering arm, and travel changes it a
    /// little.
    double steer = 0.0;
    // Where the kingpin meets the ground, from the middle of the contact patch of the wheel straight ahead
    // (m)
    /// Inwards
    double scrub = 0.0;
    /// Forwards
    double trail = 0.0;
    /// Of the spring and damper on the wheel: 1 at rest
    double springLeverage = 1.0;
    /// Of the wheel on the rack: 1 at rest and straight ahead
    double steeringLeverage = 1.0;
    // How far the contact patch and the wheel's centre go inwards and forwards for each metre up. A force
    // along the way they go also loads the spring, which is what gives roll centres, anti-dive and
    // anti-squat.
    double patchInwards = 0.0;
    double patchForwards = 0.0;
    double hubInwards = 0.0;
    double hubForwards = 0.0;
    /// How much lower steering has put the wheel's centre against the body (m)
    double steeringDrop = 0.0;
};

/// The links of one axle's wheels as solid geometry (the web's `suspension-kinematics.ts` and
/// `strut-kinematics.ts`). What depends on travel alone is worked out once, for every 2.5 mm.
class Suspension {
public:
    explicit Suspension(const SuspensionPoints& points);

    /// `travel` is up from rest (m), held within 160 mm. `steer` is what the steering asks for (rad, positive
    /// to the left), and `radius` the loaded tyre's (m).
    WheelStance at(double travel, double steer, bool left, double radius) const;

    /// What the rack moves for each radian asked for (m)
    double rackTravel() const { return rackTravel_; }

private:
    /// The part that carries the wheel, with its travel but not yet turned to where the tie rod holds it
    struct Upright {
        Vector3 lowerBall;
        /// The kingpin's direction, one long
        Vector3 kingpin;
        // From the lower ball
        Vector3 arm;
        Vector3 hub;
        /// The wheel's, pointing inwards
        Vector3 axle;
        // For each metre of the lower ball's travel
        Vector3 ballSpeed;
        Vector3 spin;
    };
    /// The same, turned about the kingpin
    struct TurnedUpright {
        /// From the lower ball
        Vector3 hub;
        Vector3 axle;
        // For each metre of the lower ball's travel
        Vector3 hubSpeed;
        Vector3 spin;
        /// rad for each metre of the rack, without sign
        double turnPerRack = 0.0;
        /// Turns speeds into those for each metre of the wheel's centre
        double perHubTravel = 1.0;
    };
    struct StraightWheel {
        double camber = 0.0;
        double toeIn = 0.0;
        Vector3 hub;
        /// Along the wheel towards the ground, one long
        Vector3 down;
        double hubInwards = 0.0;
        double hubForwards = 0.0;
        // For each metre of the tyre's radius
        double patchInwards = 0.0;
        double patchForwards = 0.0;
        double turnPerRack = 0.0;
    };
    /// For one travel
    struct Row {
        Vector3 upperBall;
        double inclination = 0.0;
        double caster = 0.0;
        Upright upright;
        StraightWheel straight;
    };

    Row rowAt(double travel) const;
    TurnedUpright turnToRack(const Upright& upright, const Vector3& rackEnd) const;

    static Row between(const Row& a, const Row& b, double t);

    SuspensionPoints points_;
    // Squared lengths, which stay the same
    double tieRodSquared_ = 0.0;
    double armSquared_ = 0.0;
    double rackTravel_ = 1.0;
    double leverageScale_ = 1.0;
    std::vector<Row> rows_;
};

} // namespace lcd
