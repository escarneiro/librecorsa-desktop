#pragma once

#include <limits>
#include <span>

namespace lcd {

// Of a big field only the cars nearest the camera are drawn, and the others cost no work but their driving (the
// web's src/lib/render/visible-cars.ts)

/// One of the other cars in a frame
struct SeenCar {
    /// From the camera (m)
    double toCamera = 0.0;
    /// From the player's car, which may not be there
    double toPlayer = std::numeric_limits<double>::infinity();
    /// The camera follows it
    bool followed = false;
    /// Drawn: in the last frame, and once chosen in this one
    bool drawn = true;
    /// When that last changed (s)
    double changed = -std::numeric_limits<double>::infinity();
};

/// Whatever the most: it is close to the player or the camera, or followed
bool alwaysDrawn(const SeenCar& car);

/// Chooses which are drawn. Two that trade places at the edge don't come and go: one that is drawn keeps its place
/// against one a little nearer, and no car changes twice within a moment.
/// @param most 0 for all of them. The cars close by may be more.
/// @param now by the clock of SeenCar::changed
/// @returns how many are drawn
int chooseDrawn(std::span<SeenCar> cars, int most, double now);

/// How many are drawn where the player leaves it to the graphics: all with High, else 12
int usualMostCars(bool high);

} // namespace lcd
