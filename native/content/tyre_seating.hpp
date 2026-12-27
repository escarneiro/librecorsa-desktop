#pragma once

#include "content/car_wheels.hpp"
#include "content/tyre_look.hpp"
#include "core/matrix.hpp"
#include "sim/car_pose.hpp"
#include "sim/ground.hpp"

#include <array>
#include <optional>

namespace lcd {

/// What a tyre is drawn like, for tyre_shape.glsl, where each of these is explained
struct TyreShape {
    using Four = std::array<double, 4>;
    Four turn{};
    Four section{};
    Four lean{};
    Four road{};
    Four acrossBelow{};
    Four acrossAbove{};
    Four acrossEnds{};
    Four alongBelow{};
    Four alongAbove{};
    Four alongEnds{};
};

/// A tyre of a car's model, and how it is now
struct ShapedPart {
    PartPlace at;
    TyreShape shape;
    TyreLook look;
    /// TyreSection's (m)
    double radius = 0.0;
    double halfWidth = 0.0;
};

/// Where a tyre darkens the road that it stands on
struct TyrePatch {
    /// To the world: x across the tyre, y up from the road, z along it
    Matrix place;
    double across = 0.0;
    double along = 0.0;
    /// 0 to 1
    double darkness = 0.0;
};

/// Puts a driven car's wheels where its physics has them and lays its tyres on the road that is drawn:
/// pressed flat, over kerbs too, and pulled about by their grip (the web's src/lib/render/corner-rig.ts). It
/// only looks: the physics doesn't know of it.
class TyreSeating {
public:
    /// A wheel of the car's model
    struct Wheel {
        /// Its hub, in the model
        Vector3 centre;
        /// From its own space to the model's, about its hub
        Matrix frame;
        TyreSection tyre;
    };
    using Wheels = std::array<std::optional<Wheel>, kWheels>;

    TyreSeating() = default;
    explicit TyreSeating(const Wheels& wheels) : wheels_(wheels) {}

    struct Seated {
        /// With its hubs as high as they are drawn
        CarPose car;
        std::array<std::optional<TyreShape>, kWheels> shapes;
        std::array<std::optional<TyrePatch>, kWheels> patches;
    };
    /// @param car its wheels as far round as they are drawn. One without a stand stays as it is
    /// @param middle CarShape::middle
    /// @param seconds since the last picture; 0 while everything stands still
    Seated seat(const CarPose& car, double middle, Ground& ground, double seconds);

private:
    Wheels wheels_;
    /// How far each tyre is pressed in, without its fastest shaking
    std::array<std::optional<double>, kWheels> pressed_;
};

} // namespace lcd
