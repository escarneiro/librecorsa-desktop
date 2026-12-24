#pragma once

#include <array>

namespace lcd {

// What a car's body gathers as it drives (the web's `updateCarSurface`, render/car-surface.ts): dirt that its
// tyres throw up off the road, which rain washes off, and water. Only to look at.

struct CarGrime {
    /// 0 to 1
    double dirt = 0.0;
    double wet = 0.0;
};

/// What it met since the last frame
struct GrimeSource {
    /// Of each tyre, 0 to 1 (TyreState::dirt)
    std::array<double, 4> tyres{};
    /// m/s
    double speed = 0.0;
    /// How wet the ground under it is, 0 to 1: mud sticks faster than dust
    double mud = 0.0;
    /// How hard it rains, 0 to 1
    double rain = 0.0;
};

/// @param seconds since the last frame
CarGrime grimeAfter(const CarGrime& before, const GrimeSource& source, double seconds);

} // namespace lcd
