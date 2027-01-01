#pragma once

#include "content/car_driver.hpp"
#include "content/model.hpp"
#include "core/matrix.hpp"
#include "sim/car_pose.hpp"

#include <array>
#include <cstddef>
#include <span>
#include <vector>

namespace lcd {

// The two single-seaters that come with the game (the web's `lc26-car-model.ts`). Their porter named the
// moving parts otherwise than the other cars' does, painted the body in zones and baked its shading

/// Whether a model is one of them
bool isFormulaCar(const Model& model);

/// Gives its parts the names that the rest of the program looks for, its materials what
/// `upgradeLc26Materials` and `applyRearRainLight` do, and its flaps shapes that lie in the car's space while
/// they are shut, so that a livery stays on them as they open. Nothing for another model
/// @param plain its materials as they are in the file, before `finishCar`
void dressFormula(Model& model, std::span<const Material> plain);

/// Gives a material a picture of its colour, which a livery's may take the place of
void paintPlain(Model& model, std::size_t material);

/// The materials painted in the livery's first, second and third colour
constexpr std::array<const char*, 3> kPaintZones{"EXT_PAINT_PRIMARY", "EXT_PAINT_SECONDARY",
                                                 "EXT_PAINT_ACCENT"};
/// The rims', whose colour a livery may choose
constexpr const char* kRimPaint = "EXT_RIM";

/// The flaps of a car's wings that open on the straights (`aeroClosed` and `aeroOpen` of their nodes)
class WingFlaps {
public:
    WingFlaps() = default;
    /// @param model after `dressFormula`
    explicit WingFlaps(const Model& model);

    /// @param open how far, from 0 to 1, the front wing's and the rear one's
    void pose(const std::array<double, 2>& open, std::vector<CarDriver::Posed>& out) const;

private:
    struct Flap {
        std::size_t node;
        bool rear;
        Placement shut;
        Placement open;
        /// From the car's space to the flap's own, as it was in the file
        Matrix fromCar;
    };
    std::vector<Flap> flaps_;
};

/// The suspension's arms, whose inner ends are on the body and whose outer ones follow the wheels (the web's
/// `suspension-arms.ts`)
class SuspensionArms {
public:
    SuspensionArms() = default;
    explicit SuspensionArms(const Model& model);

    struct Hub {
        Vector3 place;
        /// + to the left
        double steer = 0.0;
    };
    /// @param hubs in the order of CarPose::wheels
    /// @param toBody from their space to the body's
    void pose(const std::array<Hub, kWheels>& hubs, const Matrix& toBody,
              std::vector<CarDriver::Posed>& out) const;

private:
    enum class Kind { Link, Wishbone, TrackRod };
    struct Arm {
        std::size_t node;
        Kind kind;
        std::size_t wheel;
        /// The outer end from the wheel's centre, in the car's axes
        Vector3 tip;
        // At rest: the inner end, how the arm lies, and from the inner end to the outer one
        Vector3 root;
        Quaternion rest;
        Vector3 reach;
        double length;
        // A wishbone's hinge, and what of `reach` is square to it and along it
        Vector3 hinge;
        Vector3 across;
        double along;
        /// The outer end's distance from the hinge, along the arm's own x
        double tipX;
    };
    std::vector<Arm> arms_;
};

} // namespace lcd
