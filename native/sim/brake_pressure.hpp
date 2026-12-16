#pragma once

/// The pressure in each wheel's brake line, which follows the pedal and the ABS with a lag (the web's
/// `brake-hydraulics.ts`)
namespace lcd {

/// Time constants (s)
struct BrakeLags {
    double build = 0.0;
    double release = 0.0;
    // While the ABS works the valves
    double absBuild = 0.0;
    double absRelease = 0.0;
};

/// For brakes worked by wire, a racing car's lines or a road car's hoses. `torque` is the brakes' most (Nm),
/// which tells the last two apart.
BrakeLags brakeLags(bool byWire, double torque);

/// The pressure after `step` seconds on the way to `wanted`, both from 0 to 1
double stepBrakePressure(double pressure, double wanted, bool abs, const BrakeLags& lags, double step);

} // namespace lcd
