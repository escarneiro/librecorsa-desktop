#pragma once

#include "content/car_driver.hpp"
#include "content/clip.hpp"
#include "content/model.hpp"
#include "content/windscreen.hpp"
#include "sim/wipers.hpp"

#include <cstddef>
#include <vector>

namespace lcd {

/// The windscreen wipers that a converted car's model has, and what its blades wipe.
///
/// Unlike the web's: there a car with an animated wiper is wiped as if by one blade in the middle, whatever
/// its own do, and one without an animation has its wiper turned about an axis that the converter guessed.
/// Here the wiped places are those that the blades themselves cross, and a wiper without an animation turns
/// over the glass.
class CarWipers {
public:
    /// None
    CarWipers() = default;
    CarWipers(const Model& model, const Windscreen& glass);

    /// Empty for a model without any (sim/wipers.hpp then has the usual ones)
    const std::vector<WiperBlade>& blades() const { return blades_; }
    /// The nodes that move
    /// @param phase WiperSwitch::phase
    std::vector<CarDriver::Posed> pose(double phase) const;

private:
    /// A wiper that has no animation
    struct Turned {
        /// In blades_
        std::size_t blade;
        /// What it turns about, and the glass's own axes there
        Vector3 pivot;
        Vector3 across;
        Vector3 up;
        /// How far it is raised to follow the glass's curve (rad), evenly from where it parks to the end of
        /// its sweep, or from one end to the other of one that parks between
        std::vector<double> raised;
        struct Part {
            std::size_t node;
            Matrix world;
            Matrix fromWorld;
        };
        std::vector<Part> parts;
    };

    void findAnimated(const Model& model, const Windscreen& glass);
    void findStill(const Model& model, const Windscreen& glass);

    std::vector<WiperBlade> blades_;
    Clip clip_;
    std::vector<Placement> rest_;
    std::vector<Turned> turned_;
};

} // namespace lcd
