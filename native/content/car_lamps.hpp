#pragma once

#include "content/car_signals.hpp"
#include "content/model.hpp"

#include <array>
#include <cstddef>
#include <vector>

namespace lcd {

/// The light that a part of the car's model gives off in a frame, in place of its material's own
struct PartGlow {
    /// In Model::nodes
    std::size_t node = 0;
    /// Of the node's mesh
    std::size_t part = 0;
    /// Linear; well over 1 for a lamp
    std::array<double, 3> light{};
    enum class Through {
        /// The material's emissive texture
        Emissive,
        /// Its colour texture, as a dash lit from behind
        Colour,
        /// No texture: the light itself
        Nothing,
        /// Its colour texture, and nothing else is seen of the part: a light's own picture, as a screen's figures are
        Unlit
    };
    Through through = Through::Emissive;
};

/// The lamps of a converted car. Those that its mod lists (`extFx.emissives`, from Assetto Corsa's lights.ini
/// and ext_config.ini) shine as the web's `car-ext-lights.ts` lights them; and at the car's tail, those that
/// aren't listed but have a lamp's name shine when it brakes, as in `car-headlights.ts`. The headlights'
/// beams, and the glare of the lamps, are Headlamps'. Not ported: race number panels, flares of other lamps.
class CarLamps {
public:
    /// @param middle CarShape::middle, for where the tail begins
    explicit CarLamps(const Model& model, double middle = 0.0);

    /// What goes on from one frame to the next; a new one for each car
    struct Memory {
        /// One for each lamp the mod lists
        std::vector<double> levels;
        double seconds = 0.0;
    };
    /// Every part with a lamp, lit or dark
    /// @param seconds since the last frame
    std::vector<PartGlow> glow(Memory& memory, const CarReadings& car, const CarSurroundings& around,
                               double seconds) const;
    /// Whether the mod lists a lamp that lights this part
    /// @param part of the node's mesh
    bool lights(std::size_t node, std::size_t part) const;

private:
    struct Place {
        std::size_t node;
        std::size_t part;
    };
    /// Parts that always shine alike
    struct Glass {
        /// Of the lamps that light it: how they are told apart
        std::vector<std::size_t> channels;
        /// Around the driver: lit as a dash rather than a lamp
        bool cabin = false;
        bool throughColour = false;
        std::vector<Place> places;
    };
    struct Channel {
        CarSignal signal;
        std::array<double, 3> on{};
        std::array<double, 3> off{};
        double lagUpS = 0.0;
        double lagDownS = 0.0;
        double blinkHz = 0.0;
        double blinkDuty = 0.5;
        double blinkOffsetS = 0.0;
        /// Dimmer in the dark
        bool adaptive = false;
        /// In glasses_
        std::vector<std::size_t> glasses;
    };
    /// A lamp only by its name
    struct TailLamp {
        Place place;
        /// Its own emissive texture gives the colour
        bool pictured;
    };

    std::vector<Glass> glasses_;
    std::vector<Channel> channels_;
    std::vector<TailLamp> tailLamps_;
    /// How much the mod wants its adaptive lamps dimmed at night, and by the headlights
    double dimming_ = 1.0;
    double headlightDimming_ = 0.35;
};

/// How brightly a cockpit's screens and lamps are lit, from 1 by day to 0.4 at night (the web's `cabin-backlight.ts`)
double cabinBacklight(double sunElevationDeg);

} // namespace lcd
