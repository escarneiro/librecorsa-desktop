#pragma once

#include "content/car_driver.hpp"
#include "content/car_signals.hpp"
#include "content/model.hpp"
#include "core/matrix.hpp"

#include <cstddef>
#include <span>
#include <vector>

namespace lcd {

/// The bonnet and the tail that a converted car's mod lets bend in a hit (`extFx.physicsMeshFx`, the web's
/// `CarExtAnimations`): they lift and tilt as the car breaks there, and rattle at speed.
///
/// Not ported, from the same list: exhausts, bonnets and bumpers that shake with the engine, and seat belts.
class CarDents {
public:
    /// How bent each is. Starts empty: as new
    struct Memory {
        struct One {
            double bent = 0.0;
            double phase = 0.0;
        };
        std::vector<One> all;
    };

    /// None
    CarDents() = default;
    explicit CarDents(const Model& model);

    bool any() const { return !panels_.empty(); }
    /// The nodes that are bent, a moment later
    /// @param moved what else moves this frame: an open bonnet bends from where it is
    std::vector<CarDriver::Posed> pose(Memory& memory, const CarReadings& car, double seconds,
                                       std::span<const CarDriver::Posed> moved) const;

private:
    struct Panel {
        struct Node {
            std::size_t node = 0;
            Matrix rest;
        };
        bool rear = false;
        std::vector<Node> nodes;
        Vector3 lifts;
        Vector3 tiltsAbout;
        /// How far it gives (m) and how fast it rattles (Hz)
        double size = 0.0;
        double rattles = 0.0;
        /// So that two don't rattle alike
        double phase = 0.0;
    };
    std::vector<Panel> panels_;
};

} // namespace lcd
