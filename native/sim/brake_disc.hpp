#pragma once

#include "core/curve.hpp"

/// The heat in brake discs, and what it does to the pads (the web's `brake-physics.ts`)
namespace lcd {

enum class DiscMaterial {
    /// F1's
    Carbon,
    /// A prototype's, which grips weakly when cold
    EnduranceCarbon,
    /// Iron discs with steel-backed pads
    Steel
};

/// As made, in mm
double usualDiscThickness(DiscMaterial material, bool front);

struct BrakeKind {
    DiscMaterial material = DiscMaterial::Carbon;
    /// The pads' grip for the disc's temperature (°C), as a share of the best. Temperatures go up. Empty: the
    /// material's own.
    CurvePoints pads;
};

/// One wheel's. Temperatures are °C, thicknesses mm.
struct BrakeDisc {
    double surface = 0.0;
    double core = 0.0;
    /// How far overheating has glazed the pads, from 0 to 1
    double glazing = 0.0;
    /// The pads' grip now, as a share of the best
    double grip = 1.0;
    double thickness = 0.0;
    double newThickness = 0.0;
};

BrakeDisc newBrakeDisc(const BrakeKind& kind, double temperature, double thickness);

double padGrip(const BrakeKind& kind, double temperature, double glazing);

struct DiscInput {
    /// Of the pads on the disc (Nm)
    double torque = 0.0;
    /// rad/s
    double spin = 0.0;
    /// The car's, for the cooling air (m/s)
    double speed = 0.0;
    /// °C
    double air = 0.0;
    /// How open the cooling ducts are: 1 as usual
    double cooling = 1.0;
    /// Of the road, from 0 to 1: spray cools too
    double wetness = 0.0;
    /// s
    double step = 0.0;
};

/// Heats, cools and wears the disc
void stepBrakeDisc(BrakeDisc& disc, const BrakeKind& kind, const DiscInput& input);

/// How the front's share of the braking grows with the pedal
struct BrakeMigration {
    /// At full pedal
    double most = 0.06;
    /// The pedal at which it starts
    double from = 0.0;
    /// Above 1, most of it is gone early in the release
    double exponent = 1.0;
};
double frontBrakeShare(double set, double pedal, const BrakeMigration& migration);

} // namespace lcd
