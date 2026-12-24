#pragma once

#include "content/car_driver.hpp"
#include "content/model.hpp"

#include <array>
#include <optional>
#include <vector>

namespace lcd {

/// A driver for a car whose model has none (the web's src/lib/render/driver-helmet.ts and driver-figure.ts):
/// a helmet where the driver's eye is, and under it, where the car has a steering wheel, a figure whose hands
/// hold it. Past half a turn they let go and take the opposite grips.
class StandInDriver {
public:
    /// Puts one into the model
    /// @returns nothing for a model with a driver, or without a place for one
    static std::optional<StandInDriver> in(Model& model);

    /// What goes on from one frame to the next; a new one for each car
    struct Memory {
        /// Half turns of the wheel that the hands let pass
        int grips = 0;
        /// Following that, while they change
        double held = 0.0;
    };
    /// @param rim the steering wheel's turn (rad), + to the right
    /// @param seconds since the last one
    std::vector<CarDriver::Posed> pose(Memory& memory, double rim, double seconds) const;

    /// Not to be drawn from the driver's own eye: the helmet and neck
    const std::vector<std::size_t>& head() const { return head_; }
    /// The suit and gloves, which the setting "Driver body" shows from there
    const std::vector<std::size_t>& body() const { return body_; }

    /// A sleeve, along its node's z: one that a camera's near plane would cut open is better not drawn
    struct Limb {
        std::size_t node;
        double length;
        double radius;
    };
    /// None without a figure
    const std::vector<Limb>& limbs() const { return limbs_; }

private:
    struct Arm {
        std::size_t upper;
        std::size_t fore;
        std::size_t glove;
    };

    Vector3 helmet_;
    /// The steering wheel's, straight ahead
    Placement wheel_;
    /// Left and right
    std::optional<std::array<Arm, 2>> arms_;
    std::vector<Limb> limbs_;
    std::vector<std::size_t> head_;
    std::vector<std::size_t> body_;
};

/// Whether a camera's near plane passes through a limb inside the picture
/// @param toCamera from the limb's space to the camera's, which looks along -z
/// @param near where that plane is, and half its width and height (m)
bool cutByNearPlane(const StandInDriver::Limb& limb, const Matrix& toCamera, const Vector3& near);

} // namespace lcd
