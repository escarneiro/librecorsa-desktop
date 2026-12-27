#pragma once

#include "content/car_driver.hpp"
#include "content/car_signals.hpp"
#include "content/clip.hpp"
#include "content/model.hpp"

#include <array>
#include <vector>

namespace lcd {

/// The parts of a converted car that a mod opens and moves: the bonnet, the boot and the doors on its extra
/// switches, and wings that rise with the speed (the web's `CarExtAnimations`). Its wipers are CarWipers'.
///
/// Unlike the web's: a wing's animation that moves what a switch moves too is left out. The Scirocco's mod
/// has its bonnet, boot and sunroof so, and in the web all three gape at speed.
class CarExtras {
public:
    /// The switches A to H
    struct Switches {
        /// The car has something on them
        std::array<bool, 8> there{};
        /// They open a door, the bonnet or the boot
        std::array<bool, 8> opens{};
        /// As the car begins
        std::array<bool, 8> on{};
    };
    /// How far each part has moved. Starts empty
    struct Memory {
        std::vector<double> at;
    };

    /// None
    CarExtras() = default;
    explicit CarExtras(const Model& model);

    const Switches& switches() const { return switches_; }
    /// The nodes that move, a moment later
    std::vector<CarDriver::Posed> pose(Memory& memory, const CarReadings& car, const CarSurroundings& around,
                                       double seconds) const;

private:
    struct Part {
        CarSignal signal;
        /// A wing that rises with the brake pedal, between the signal's ends
        bool byPedal = false;
        /// An airbrake: only once this fast, and with the speed (km/h); 0 and 0 for the pedal alone
        double brakesFrom = 0.0;
        double brakesTo = 0.0;
        /// The whole way (s)
        double takes = 0.0;
        bool loops = false;
        /// Begins and ends gently; else it follows its signal
        bool eased = false;
        Clip clip;
        /// Of each of the clip's tracks
        std::vector<Placement> rest;
        // Without a clip: turned and moved from its rest
        std::size_t node = 0;
        Vector3 axis;
        double angle = 0.0;
        Vector3 way;
    };
    static double wanted(const Part& part, const CarReadings& car, const CarSurroundings& around);

    Switches switches_;
    std::vector<Part> parts_;
};

} // namespace lcd
