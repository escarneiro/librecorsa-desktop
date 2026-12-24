#pragma once

#include "content/model.hpp"
#include "sim/car_pose.hpp"

#include <array>
#include <cstddef>
#include <optional>
#include <vector>

namespace lcd {

/// One part of the mesh of one of a model's nodes
struct PartPlace {
    std::size_t node = 0;
    std::size_t part = 0;

    friend bool operator==(const PartPlace&, const PartPlace&) = default;
};

/// How much of a part is there: 0 isn't drawn at all, 1 is as its material has it
struct PartShare {
    PartPlace at;
    double share = 1.0;
};

/// A tyre's shape as the car's file has it, about its axle (m)
struct TyreSection {
    PartPlace at;
    /// Unloaded, and half its tread's width, as the converter measured them
    double radius = 0.34;
    double halfWidth = 0.16;
    /// Of its own triangles: where it sits on the rim, the top of its side, and its crown
    double bead = 0.0;
    double shoulder = 0.0;
    double crown = 0.0;
};

/// A car's wheels made ready to be drawn turning: a wheel turns some 200 degrees between two pictures at 250
/// km/h, so its spokes would stand still or turn backwards. At speed a blurred rim takes their place, the
/// model's own or a disc of the rim's colour (the web's src/lib/render/wheel-blur.ts).
class CarWheels {
public:
    CarWheels() = default;
    /// Changes the model: each wheel turns about its own axle, coarse treads get twice the segments, and a
    /// rim without a blurred one gets its disc
    explicit CarWheels(Model& model);

    /// Which parts aren't there whole in this picture
    /// @param rimSpeeds how fast each tyre's tread goes round (m/s)
    std::vector<PartShare> shares(const std::array<double, kWheels>& rimSpeeds);

    const std::array<std::optional<TyreSection>, kWheels>& tyres() const { return tyres_; }

private:
    struct Rim {
        /// Its spokes, which go at speed unless the disc lies over them
        std::vector<PartPlace> spokes;
        bool spokesGo = false;
        /// The blurred one: what is solid in it, there or not, and what fades in, with how much of it at most
        std::vector<PartPlace> solid;
        std::vector<PartPlace> fading;
        /// Where nothing fades: whether the blurred one is there
        bool swapped = false;
    };

    std::array<std::optional<Rim>, kWheels> rims_;
    std::array<std::optional<TyreSection>, kWheels> tyres_;
    /// Blurred rims with nothing to stand in for
    std::vector<PartPlace> never_;
};

/// How far each wheel is drawn turned. It never turns by more than half the way between two of seven spokes
/// from one picture to the next, so that it can't seem to turn backwards; a locked wheel stands still.
class DrawnSpin {
public:
    /// @param spin how far it has really turned (rad)
    /// @param rimSpeed of its tread (m/s)
    /// @param radius of the tyre (m)
    /// @param seconds since the last picture
    double next(std::size_t wheel, double spin, double rimSpeed, double radius, double seconds);

private:
    struct Wheel {
        double real;
        double drawn;
    };
    std::array<std::optional<Wheel>, kWheels> wheels_;
};

} // namespace lcd
