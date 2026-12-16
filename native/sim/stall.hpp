#pragma once

/// Stalling the engine, starting it again, and the clutch pedal (the web's `stall-controller.ts`). Only with
/// a clutch that the driver works.
namespace lcd {

/// How much a clutch holds, from 0 to 1, with its pedal from 0 (up) to 1. It has play at both ends.
double pedalClutch(double pedal);

/// rpm. Slower, the engine dies.
double stallRpm(double idle);

struct Stall {
    bool stalled = false;
    // Seconds that it has turned too slowly, and that the starter has turned it
    double tooSlow = 0.0;
    double cranked = 0.0;
};

/// What the engine's stalling depends on. Speeds are the engine's, in rad/s.
struct StallInput {
    double time = 0.0;
    bool inGear = false;
    /// 1 when closed
    double clutch = 0.0;
    double pedal = 0.0;
    double throttle = 0.0;
    /// That the wheels would turn it at, negative backwards
    double byWheels = 0.0;
    double idle = 0.0;
    /// As `stallRpm`
    double dies = 0.0;
};

/// Returns the engine's speed, which the starter may raise
double stepStall(Stall& stall, const StallInput& input, double speed);

/// For a clutch that works by itself: a stalled engine runs again. Returns its speed.
double endStall(Stall& stall, double speed, double idle);

} // namespace lcd
