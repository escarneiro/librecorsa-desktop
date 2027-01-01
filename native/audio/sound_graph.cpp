#include "audio/sound_graph.hpp"

#include <algorithm>
#include <stdexcept>

#if defined(__x86_64__) || defined(_M_X64)
#include <xmmintrin.h>
#endif

// Ported from Chromium 157.0.8103.38's audio_handler.cc and gain_handler.cc (Copyright 2022 The Chromium Authors,
// BSD-style: the notice is in LICENSE.chromium). The names in comments are Chromium's.

namespace lcd {

namespace {

/// The destination: its inputs summed into two channels, always worked out
class Destination : public SoundNode {
public:
    using SoundNode::SoundNode;

private:
    void process() override {
        out_.zero(2);
        out_.add(in_);
    }
    bool silenceCarriesOn() const override { return false; }
};

/// Denormal numbers flushed to zero while it lives (Chromium's DenormalDisabler), as on its sound thread
class NoDenormals {
public:
    NoDenormals() noexcept {
#if defined(__x86_64__) || defined(_M_X64)
        saved_ = _mm_getcsr();
        // Flush to zero and denormals are zero
        _mm_setcsr(saved_ | 0x8040);
#endif
    }
    ~NoDenormals() {
#if defined(__x86_64__) || defined(_M_X64)
        _mm_setcsr(saved_);
#endif
    }
    NoDenormals(const NoDenormals&) = delete;
    NoDenormals& operator=(const NoDenormals&) = delete;

private:
#if defined(__x86_64__) || defined(_M_X64)
    unsigned saved_ = 0;
#endif
};

} // namespace

void Bus::zero(int count) {
    channels = count;
    silent = true;
    for (auto& channel : data)
        channel.fill(0.0f);
}

void Bus::add(const Bus& from) {
    if (from.silent)
        return;
    if (channels == 1 && from.channels == 2) {
        // One side after the other, as Chromium adds them
        for (const auto& side : from.data)
            for (std::size_t i = 0; i < static_cast<std::size_t>(kQuantum); i++)
                data[0][i] += 0.5f * side[i];
        silent = false;
        return;
    }
    for (int c = 0; c < channels; c++) {
        const auto& source = from.data[static_cast<std::size_t>(from.channels == 1 ? 0 : std::min(c, 1))];
        auto& target = data[static_cast<std::size_t>(c)];
        for (std::size_t i = 0; i < static_cast<std::size_t>(kQuantum); i++)
            target[i] += source[i];
    }
    silent = false;
}

SoundNode::SoundNode(SoundGraph& graph) : graph_(graph) {}

void SoundNode::connect(SoundNode& to) {
    if (&to.graph_ != &graph_)
        throw std::logic_error("Sound nodes of two graphs can't be joined");
    to.inputs_.push_back(this);
}

void SoundNode::connect(SoundNode& to, Param& value) {
    if (&to.graph_ != &graph_)
        throw std::logic_error("Sound nodes of two graphs can't be joined");
    to.movers_.push_back(this);
    value.inputs_.push_back(this);
}

const SoundClock& SoundNode::clock() const {
    return graph_.clock();
}

bool SoundNode::silenceCarriesOn() const {
    return lastSounded_ + latency() + tail() < clock().now();
}

void SoundNode::run() {
    // PullInputs: the inputs summed, into as many channels as the widest has
    int channels = 1;
    for (const SoundNode* input : inputs_)
        channels = std::max(channels, input->out_.channels);
    in_.zero(std::min(channels, mostChannels()));
    for (const SoundNode* input : inputs_)
        in_.add(input->out_);
    const bool silentInputs = in_.silent;
    if (silentInputs && silenceCarriesOn()) {
        out_.zero(out_.channels);
        processParamsOnly();
    } else {
        out_.silent = false;
        process();
    }
    if (!silentInputs)
        lastSounded_ = static_cast<double>(clock().frame + kQuantum) / clock().sampleRate;
}

SoundGraph::SoundGraph(double sampleRate) {
    clock_.sampleRate = sampleRate;
    destination_ = &add<Destination>();
}

SoundGraph::~SoundGraph() = default;

void SoundGraph::start(SoundControl* control) {
    if (started_)
        throw std::logic_error("A sound graph starts once");
    // Each node after all of those it hears, from the destination back
    std::vector<int> state(nodes_.size(), 0);
    const auto index = [&](const SoundNode* node) {
        for (std::size_t i = 0; i < nodes_.size(); i++)
            if (nodes_[i].get() == node)
                return i;
        throw std::logic_error("A sound node outside its graph");
    };
    const auto visit = [&](auto& self, SoundNode* node) -> void {
        const std::size_t i = index(node);
        if (state[i] == 2)
            return;
        if (state[i] == 1)
            throw std::logic_error("A sound graph can't loop back on itself");
        state[i] = 1;
        for (SoundNode* input : node->inputs_)
            self(self, input);
        for (SoundNode* mover : node->movers_)
            self(self, mover);
        state[i] = 2;
        order_.push_back(node);
    };
    visit(visit, destination_);
    control_ = control;
    started_ = true;
}

void SoundGraph::quantum() noexcept {
    if (control_)
        control_->beforeQuantum(now());
    for (SoundNode* node : order_)
        node->run();
    clock_.frame += kQuantum;
}

void SoundGraph::render(std::span<float> stereo) noexcept {
    const NoDenormals flushed;
    std::size_t done = 0;
    const std::size_t frames = stereo.size() / 2;
    while (done < frames) {
        if (left_ == 0) {
            if (!started_) {
                std::fill(stereo.begin() + static_cast<std::ptrdiff_t>(done * 2), stereo.end(), 0.0f);
                return;
            }
            quantum();
            left_ = kQuantum;
        }
        const Bus& out = destination_->out_;
        const int from = kQuantum - left_;
        const auto take = std::min<std::size_t>(static_cast<std::size_t>(left_), frames - done);
        for (std::size_t i = 0; i < take; i++) {
            const auto at = static_cast<std::size_t>(from) + i;
            stereo[(done + i) * 2] = out.data[0][at];
            stereo[(done + i) * 2 + 1] = out.data[1][at];
        }
        done += take;
        left_ -= static_cast<int>(take);
    }
}

GainNode::GainNode(SoundGraph& graph, float initial, bool mono)
    : SoundNode(graph), gain(graph.clock(), initial), mono_(mono) {}

void GainNode::process() {
    out_.channels = in_.channels;
    if (gain.changing() && gain.audioRate()) {
        gain.compute(values_);
        for (int c = 0; c < out_.channels; c++)
            for (std::size_t i = 0; i < static_cast<std::size_t>(kQuantum); i++)
                out_.data[static_cast<std::size_t>(c)][i] = in_.data[static_cast<std::size_t>(c)][i] * values_[i];
        out_.silent = in_.silent;
        return;
    }
    const float g = gain.finalValue();
    if (g == 0.0f || in_.silent) {
        out_.zero(out_.channels);
        return;
    }
    for (int c = 0; c < out_.channels; c++)
        for (std::size_t i = 0; i < static_cast<std::size_t>(kQuantum); i++)
            out_.data[static_cast<std::size_t>(c)][i] = in_.data[static_cast<std::size_t>(c)][i] * g;
}

void GainNode::processParamsOnly() {
    gain.compute(values_);
}

} // namespace lcd
