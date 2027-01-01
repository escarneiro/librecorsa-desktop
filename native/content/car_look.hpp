#pragma once

#include "content/model.hpp"
#include "core/vector3.hpp"

#include <array>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace lcd {

/// A lit part of a headlamp, for a model whose lamp has one picture for its housing, reflector and light
/// guides: the piece of the picture that this place lies in (0 to 1 from the top left), and how strongly it
/// glows
struct LampIsland {
    double u = 0.0;
    double v = 0.0;
    double glow = 1.0;
};

/// Where a car's lamps are, measured on its model (m, from the road under its centre of gravity), in place of
/// its class's usual places: the web's CAR_PROFILE_OVERRIDES
struct LampPlan {
    double halfWidth = 0.0;
    double height = 0.0;
    double frontAt = 0.0;
    double flare = 0.0;
    double rearFlare = 0.0;
    /// One side's (those off the middle are on both): across, up, along, and how large its glare is
    std::vector<std::array<double, 4>> rear;
    std::vector<LampIsland> islands;
};

/// What the packages of LibreCorsa's own cars say of a car's look (`look` in the mod.json, written by
/// native/packaging/content/pack.py). The web has it in its code, by the car's id
struct CarLook {
    std::optional<LampPlan> lamps;
    /// The view over the steering wheel, from the driver's eye
    struct OverWheel {
        Vector3 fromEye;
        double pitchDeg = 0.0;
        double fieldOfViewDeg = 0.0;
    };
    std::optional<OverWheel> overWheel;
    /// The driver's eye, from the middle of the steering wheel, in place of the model's
    struct Cockpit {
        Vector3 fromWheel;
        double pitchDeg = 0.0;
        double fieldOfViewDeg = 0.0;
    };
    std::optional<Cockpit> cockpit;
    /// The screen in the steering wheel that shows a prototype's page, and the pictures before it that the
    /// page takes the place of: their materials
    struct WheelPage {
        std::string screen;
        std::vector<std::string> hides;
    };
    std::optional<WheelPage> wheelPage;
    /// A wiper that is part of the bodywork: the material and the box that its triangles are in (m), and how
    /// it is laid down about its pivot, from one direction to the other
    struct Wiper {
        std::string material;
        Vector3 low;
        Vector3 high;
        Vector3 pivot;
        Vector3 from;
        Vector3 to;
    };
    std::optional<Wiper> wiper;
    /// The material of glass some of whose triangles look into the car instead of out of it, or are there
    /// twice: both show as darker shards
    std::string mendedGlass;
    /// How far ahead of the driver's eye the cockpit's view is (m)
    double cockpitForward = 0.0;
};

/// @param json the `look` object
/// @throws std::runtime_error when a value is missing, of the wrong kind or absurd
CarLook carLookOf(std::string_view json);

/// Puts on the model what its look changes of it: the driver's eye, a wiper that is laid down, and
/// glass without its shards
void wearLook(Model& model, const CarLook& look);

/// How strongly each triangle glows, or -1 for not at all: those of a piece join where their corners in the
/// picture meet (the web's `islandGlowPerTriangle`)
/// @param places three for each triangle
std::vector<float> islandGlow(std::span<const std::array<float, 2>> places,
                              std::span<const LampIsland> islands);

/// The picture of a lamp's lit parts, white where they glow (the web's `lampIslandMask`); nothing if no
/// island lies on these triangles
/// @param size its width and height
std::optional<Image> islandMask(std::span<const std::array<float, 2>> places,
                                std::span<const LampIsland> islands, int size);

} // namespace lcd
