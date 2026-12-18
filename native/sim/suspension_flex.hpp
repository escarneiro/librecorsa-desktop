#pragma once

namespace lcd {

/// How far the links and bushings of one axle give way under the tyres' forces (the web's
/// `suspension-compliance.ts`), in rad/N
struct SuspensionFlex {
    /// The bottom of the wheel pushed inwards by its side force
    double camber = 0.0;
    // Rear wheels only
    /// Steered into the bend by the side force
    double toeSideways = 0.0;
    /// Toe-in under power, and out when braking
    double toeAlong = 0.0;
};

/// From degrees per kN, as cars' data has them. A front axle keeps only its camber.
SuspensionFlex suspensionFlex(double camber, double toeSideways, double toeAlong, bool front);

/// What one wheel has given way by (rad), positive to the left
struct FlexedWheel {
    double camber = 0.0;
    double steer = 0.0;
};

/// `along` and `sideways` are the tyre's forces (N), positive forwards and to the left. It takes about 15 ms
/// to give way.
void stepFlex(FlexedWheel& wheel, const SuspensionFlex& flex, bool left, double along, double sideways,
              double step);

} // namespace lcd
