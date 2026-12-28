#pragma once

#include "hud/blade.hpp"
#include "sim/drive_state.hpp"

#include <array>
#include <string>

/// What the HUD's "Suspension & aero" says of the car (the web's `F12026ChannelsPanel.tsx`), for whoever sets
/// it up. Without the wing's flap, which no car here has.
namespace lcd::hud {

struct SuspensionCard {
    /// The front left first
    struct Wheel {
        /// Percent, and what is left before the bump stop (mm)
        std::string slip;
        std::string gap;
        /// Loss on the bump stop, Caution just before it, Slate elsewhere
        Tone gapTone = Tone::Slate;
        std::string grip;
        /// Loss past the limit, Caution close to it, Chalk with some to spare
        Tone gripTone = Tone::Chalk;
        /// The bar, 0 to 1
        double fill = 0.0;

        bool operator==(const Wheel&) const = default;
    };
    std::array<Wheel, kWheels> wheels;
    std::string height;
    std::string balance;
    std::string locking;
    bool traction = false;
    bool abs = false;
    bool wall = false;

    bool operator==(const SuspensionCard&) const = default;
};
SuspensionCard suspensionCard(const DriveState& car);

} // namespace lcd::hud
