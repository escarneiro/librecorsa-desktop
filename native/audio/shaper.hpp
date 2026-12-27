#pragma once

// The nodes that only the menus' sounds need, as Chromium plays them: a wave shaper, a panner and a convolver

#include "audio/sound_graph.hpp"

#include <array>
#include <cstddef>
#include <memory>
#include <span>
#include <vector>

namespace lcd {

/// WaveShaperNode: each sample looked up in a curve over -1 to 1. `Twice` works it out at twice the rate,
/// which keeps the overtones it makes from folding back, and delays the sound by 128 frames.
class WaveShaperNode : public SoundNode {
public:
    enum class Oversample { None, Twice };
    WaveShaperNode(SoundGraph& graph, std::vector<float> curve, Oversample oversample);

private:
    static constexpr std::size_t kUpTaps = 128;
    /// The down-sampler's odd terms: the even ones are zero but for the middle
    static constexpr std::size_t kDownTaps = 128;
    /// What a channel keeps from the quantum before
    struct State {
        std::array<float, kUpTaps + kQuantum> up{};
        std::array<float, 2 * kDownTaps + 2 * static_cast<std::size_t>(kQuantum)> down{};
    };

    void process() override;
    double latency() const override;
    float shaped(float x) const;
    void twice(State& state, std::span<const float, kQuantum> in, std::span<float, kQuantum> out) const;

    std::vector<float> curve_;
    Oversample oversample_;
    std::array<float, kUpTaps> upKernel_{};
    std::array<float, kDownTaps> downKernel_{};
    std::array<State, 2> state_{};
};

/// StereoPannerNode with a fixed place. As the web's menus leave the node out for a sound in the middle, 0
/// passes it on as it is.
class PanNode : public SoundNode {
public:
    using SoundNode::SoundNode;
    /// -1 left to 1 right
    void set(float pan) { pan_ = pan; }

private:
    void process() override;
    float pan_ = 0.0f;
};

/// ConvolverNode with a stereo impulse, not normalised: the sound of a room. Worked out in blocks of two
/// sizes, so that it adds no delay and no quantum has much to do.
class ConvolverNode : public SoundNode {
public:
    ConvolverNode(SoundGraph& graph, const std::array<std::vector<float>, 2>& impulse);
    ~ConvolverNode() override;

private:
    class Blocks;
    static constexpr std::size_t kTail = 2048;

    void process() override;
    double tail() const override { return tail_; }

    std::unique_ptr<Blocks> head_;
    std::unique_ptr<Blocks> rest_;
    std::array<std::vector<float>, 2> gathered_;
    std::array<std::vector<float>, 2> ready_;
    std::size_t at_ = 0;
    double tail_ = 0.0;
};

} // namespace lcd
