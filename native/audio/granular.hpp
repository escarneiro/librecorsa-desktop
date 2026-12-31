#pragma once

// An engine recorded as sweeps of its revs, played cycle by cycle (two crank turns each) at whatever revs the car is
// at: each cycle stretched to their length, on into the next recorded one while that is near them, else across, over
// one cycle, into one that is (the web's `granular-engine.ts`).

#include "audio/sound_buffer.hpp"
#include "audio/sound_graph.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace lcd {

struct GranularOptions {
    /// How far the next recorded cycle may be from the revs, and still be played on into (a share of them)
    double trigger = 0.03;
    /// How near them a cycle crossed into was recorded
    double window = 0.012;
    /// Every sweep turns with the crank all the time, a silent one's too
    bool lockstep = false;
};

/// One sweep's read heads
class SweepPlayer {
public:
    /// @param sweep its first channel is played
    /// @param grains where each cycle begins (frames of it), and the last one ends: two at least
    /// @param rate the sound's it plays into (Hz)
    SweepPlayer(std::shared_ptr<const SoundBuffer> sweep, std::vector<double> grains, double rate,
                const GranularOptions& options, std::uint32_t seed);

    /// The next frame, at these revs
    double sample(double rpm);
    /// The same unheard
    void advance(double rpm);

private:
    double random();
    /// The first place in `sorted_` at or above x
    std::ptrdiff_t lower(double x) const;
    std::ptrdiff_t pick(double rpm, std::ptrdiff_t other);
    double read(std::ptrdiff_t cycle, double phase) const;
    double alike(std::ptrdiff_t one, std::ptrdiff_t other) const;
    void next(double rpm);
    void turn(double rpm);

    std::shared_ptr<const SoundBuffer> sweep_;
    std::vector<double> grains_;
    std::ptrdiff_t count_;
    double rate_;
    GranularOptions options_;
    std::uint32_t seed_;
    /// Each cycle's revs, without the recording's jitter; the cycles in their order, and theirs in it
    std::vector<double> revs_;
    std::vector<std::ptrdiff_t> order_;
    std::vector<double> sorted_;
    /// The cycle played, and the one crossed into (-1: none)
    std::ptrdiff_t from_ = -1;
    std::ptrdiff_t to_ = -1;
    double phase_ = 0.0;
    /// How alike the two are
    double likeness_ = 0.0;
};

/// The engine: its sweeps together, heard from outside in this node's sound and from the cockpit in `inside`'s
class GranularNode : public SoundNode {
public:
    struct Track {
        std::shared_ptr<const SoundBuffer> sweep;
        std::vector<double> grains;
        /// On the throttle, or on the overrun
        bool on = true;
        /// Its level outside and in the cockpit
        std::array<double, 2> levels{};
    };
    /// What each layer is heard at
    struct Weights {
        std::array<double, 2> on{};
        std::array<double, 2> off{};
    };

    /// @param outside, inside where it plays
    GranularNode(SoundGraph& graph, std::vector<Track> tracks, const GranularOptions& options, SoundNode& outside,
                 SoundNode& inside);

    void set(double rpm, const Weights& weights, double now, double pitchTau, double tau);

private:
    class Inside;
    /// A value for the quantum: one where it doesn't change, else each frame's
    struct Values {
        std::array<float, kQuantum> each{};
        bool one = true;
        double at(std::size_t k) const { return static_cast<double>(each[one ? 0 : k]); }
    };

    void process() override;
    bool silenceCarriesOn() const override { return false; }
    static void compute(Param& param, Values& into);

    struct Playing {
        SweepPlayer player;
        bool on;
        std::array<double, 2> levels;
    };
    std::vector<Playing> tracks_;
    bool lockstep_;
    Param rpm_;
    /// By view
    std::array<Param, 2> on_;
    std::array<Param, 2> off_;
    Values revs_;
    std::array<Values, 2> onValues_;
    std::array<Values, 2> offValues_;
    /// The cockpit's sound of this quantum
    Bus inside_;
};

} // namespace lcd
