#pragma once

// What the car's own layers don't cover (the web's `contact-acoustics.ts`): the tyres' roar on asphalt, the
// dampers' thump and the chassis's rattle, brakes that squeal, and stones off dirty tyres in the wheel arches

#include "audio/nodes.hpp"
#include "audio/sound_buffer.hpp"
#include "audio/sound_graph.hpp"

#include <array>
#include <limits>
#include <memory>

namespace lcd {

struct CarSoundInputs;

class ContactRig {
public:
    /// Builds its nodes into `graph` and plays into `destination`. `noise` is what the car's other layers
    /// loop
    ContactRig(SoundGraph& graph, SoundNode& destination, const std::shared_ptr<const SoundBuffer>& noise);

    /// One frame, `seconds` after the last (on the sound thread, between quanta)
    /// @param closed a closed car, whose shell muffles it from inside, with steel discs
    /// @param roar how much of the tyres' roar to play: less under a bank's own
    void update(const CarSoundInputs& in, bool closed, double roar, double seconds);
    /// The next frame begins anew, whatever came before
    void reset() { fresh_ = true; }

private:
    struct Voice {
        BiquadNode* filter = nullptr;
        GainNode* gain = nullptr;
    };
    struct Wheel {
        double shockSpeed = 0.0;
        /// Smoothed (m/s²)
        double shockAcceleration = 0.0;
        double onAsphalt = 0.0;
        double brake = 0.0;
        /// Of the way to the next stone
        double stone = 0.0;
    };

    Voice noiseVoice(const std::shared_ptr<const SoundBuffer>& noise, float hertz, float q, double from);

    SoundGraph& graph_;
    BiquadNode* out_ = nullptr;
    Voice roar_;
    Voice rattle_;
    Voice stones_;
    OscillatorNode* thumpOsc_ = nullptr;
    GainNode* thumpGain_ = nullptr;
    OscillatorNode* brakeOsc_ = nullptr;
    OscillatorNode* brakeRing_ = nullptr;
    BiquadNode* brakeFilter_ = nullptr;
    GainNode* brakeGain_ = nullptr;

    bool fresh_ = true;
    double lastTime_ = -std::numeric_limits<double>::infinity();
    double lastPlace_ = std::numeric_limits<double>::quiet_NaN();
    std::array<Wheel, 4> wheels_{};
};

} // namespace lcd
