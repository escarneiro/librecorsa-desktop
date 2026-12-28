#pragma once

#include "hud/blade.hpp"
#include "hud/hud_format.hpp"
#include "sim/lap_recorder.hpp"

#include <array>
#include <optional>
#include <string>
#include <vector>

/// What the HUD says of a lap once it is over (the web's `LapSummary.tsx`): one line for a few seconds, and
/// the card that it opens into. Without what sends a lap to the online boards. UTF-8.
namespace lcd::hud {

struct LapCard {
    /// "Lap 3", or "Run 3" on a hill climb
    std::string title;
    std::string time;

    struct Status {
        /// Empty for none: a first lap that isn't a best
        std::string words;
        Tone tone = Tone::Chalk;
        /// The gap to the best: 1 faster, -1 slower
        std::optional<int> trend;

        bool operator==(const Status&) const = default;
    };
    /// On the line, and longer on the card
    Status line;
    Status card;

    struct Sector {
        std::string time;
        std::string words;
        /// Best, Caution when it was slower, Slate without a time
        Tone tone = Tone::Slate;

        bool operator==(const Sector&) const = default;
    };
    std::array<Sector, 3> sectors;

    struct Figure {
        std::string value;
        std::string words;

        bool operator==(const Figure&) const = default;
    };
    /// The top and mean speeds, and how much on the throttle and the brakes
    std::array<Figure, 4> figures;
    std::string theoretical;

    struct Corner {
        int number = 0;
        std::string name;
        /// "87 km/h"
        std::string speed;
        /// To the best through it: "+1.2", "0.0", "-" with none
        std::string change;
        /// Gain, Caution, or Slate for no change
        Tone tone = Tone::Slate;
        /// Of its bar, percent
        double height = 0.0;

        bool operator==(const Corner&) const = default;
    };
    std::vector<Corner> corners;
    /// The one that changed most
    std::size_t picked = 0;

    bool operator==(const LapCard&) const = default;
};

/// @param number of the lap, as the HUD counts them
LapCard lapCard(const LapSummary& lap, int number, SpeedUnit unit, bool hillClimb);

} // namespace lcd::hud
