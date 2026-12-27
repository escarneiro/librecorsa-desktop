#pragma once

#include "content/car_wheels.hpp"
#include "content/model.hpp"

#include <array>
#include <optional>
#include <vector>

/// The glass before and beside a closed car's driver, found in its model as the web's windscreen-water.ts
/// finds it: by its material's name, where it is and how it leans. All places are in the model.
namespace lcd {

struct Windscreen {
    std::vector<PartPlace> parts;
    /// Its glass is seen from inside by its triangles' fronts, or else by their backs. Glass with two skins
    /// has both: this is the one to draw on.
    bool fronts = false;
    /// The plane that fits it best: its middle, along it to the car's left and up, and out of the car
    Vector3 origin;
    Vector3 across;
    Vector3 up;
    Vector3 out;
    /// Its reach from the origin along `across` and `up` (m)
    double left = 0.0;
    double right = 0.0;
    double bottom = 0.0;
    double top = 0.0;

    double width() const { return right - left; }
    double height() const { return top - bottom; }
    /// Across, up and out from its lower corner (m)
    Vector3 onGlass(const Vector3& place) const;
};

/// @param eye the driver's
/// @returns none for an open car
std::optional<Windscreen> findWindscreen(const Model& model, const Vector3& eye);

struct SideWindow {
    PartPlace part;
    bool fronts = false;
};
/// The windscreen's own part is among them where a model has all its windows in one
std::vector<SideWindow> findSideWindows(const Model& model, const Vector3& eye);

/// All the glass that the driver sees rain on, ready to be drawn
struct CarGlass {
    struct Corner {
        std::array<float, 3> place;
        std::array<float, 3> normal;
    };
    /// Of one part of the model
    struct Sheet {
        std::size_t first = 0;
        std::size_t count = 0;
        /// Its fronts are seen from inside, or its backs
        bool fronts = false;
        /// A side window, or the windscreen
        bool side = false;
    };

    std::optional<Windscreen> windscreen;
    /// Three for each triangle; its front is where they go round to the left
    std::vector<Corner> corners;
    std::vector<Sheet> sheets;
};
/// @param eye the driver's
CarGlass carGlass(const Model& model, const Vector3& eye);

} // namespace lcd
