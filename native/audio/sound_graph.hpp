#pragma once

// A small Web Audio: nodes joined into a graph and worked out a quantum (128 frames) at a time, as Chromium does,
// so the web version's car sound plays here as it does there. Built on one thread, then played on the sound
// thread: after `start()` nothing in it allocates, waits or reads a file.

#include "audio/output.hpp"
#include "audio/param.hpp"

#include <array>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

namespace lcd {

/// One quantum of sound, 1 or 2 channels
struct Bus {
    int channels = 1;
    /// All zeros, as Chromium marks a bus that nobody wrote to
    bool silent = true;
    std::array<std::array<float, kQuantum>, 2> data{};

    void zero(int count);
    /// Adds `from`, mixed to this bus's channels as Web Audio's "speakers" rule does (mono to both, half of
    /// each to mono). A silent bus adds nothing.
    void add(const Bus& from);
};

class SoundGraph;

class SoundNode {
public:
    explicit SoundNode(SoundGraph& graph);
    virtual ~SoundNode() = default;
    SoundNode(const SoundNode&) = delete;
    SoundNode& operator=(const SoundNode&) = delete;

    /// Feeds this node's sound into `to`. Only before the graph starts.
    void connect(SoundNode& to);
    /// Adds this node's sound to a value of `to`'s, frame by frame. Only before the graph starts.
    void connect(SoundNode& to, Param& value);
    const Bus& output() const { return out_; }

protected:
    friend class SoundGraph;

    /// Works out `out_` for this quantum, from `in_`
    virtual void process() = 0;
    /// Moves its params on without making sound, while its inputs are silent (ProcessOnlyAudioParams)
    virtual void processParamsOnly() {}
    /// Its inputs have been silent long enough for its output to be silent too (PropagatesSilence)
    virtual bool silenceCarriesOn() const;
    /// Seconds by which it delays its input
    virtual double latency() const { return 0.0; }
    /// Seconds it keeps sounding once its input stops
    virtual double tail() const { return 0.0; }
    /// The inputs are summed into at most this many channels ("max" or "clamped-max")
    virtual int mostChannels() const { return 2; }

    const SoundClock& clock() const;

    SoundGraph& graph_;
    /// The inputs summed
    Bus in_;
    Bus out_;
    std::vector<SoundNode*> inputs_;
    /// Those that move its values: worked out before it
    std::vector<SoundNode*> movers_;

private:
    /// ProcessIfNecessary
    void run();
    double lastSounded_ = 0.0;
};

/// What drives the graph's values, called on the sound thread before each quantum: the only place, once it has
/// started, where params may be changed and sources started or stopped
class SoundControl {
public:
    virtual ~SoundControl() = default;
    /// @param now the time of the quantum about to be worked out (s)
    virtual void beforeQuantum(double now) noexcept = 0;
};

class SoundGraph : public AudioSource {
public:
    explicit SoundGraph(double sampleRate = kSampleRate);
    ~SoundGraph() override;

    /// A new node in the graph, kept as long as the graph
    template <class Node, class... Args> Node& add(Args&&... args) {
        auto node = std::make_unique<Node>(*this, std::forward<Args>(args)...);
        Node& made = *node;
        nodes_.push_back(std::move(node));
        return made;
    }
    /// Where the sound leaves: stereo, as a context's destination
    SoundNode& destination() { return *destination_; }
    /// Puts the nodes in order. After this no node is added or connected.
    void start(SoundControl* control = nullptr);

    const SoundClock& clock() const { return clock_; }
    double sampleRate() const { return clock_.sampleRate; }
    /// The time of the quantum being worked out, or of the next one (s)
    double now() const { return clock_.now(); }

    /// Works out the next quanta (left, right interleaved). Turns off denormal numbers meanwhile, as Chromium does.
    void render(std::span<float> stereo) noexcept override;

private:
    void quantum() noexcept;

    SoundClock clock_;
    std::vector<std::unique_ptr<SoundNode>> nodes_;
    SoundNode* destination_ = nullptr;
    /// Those the destination hears, each after its inputs; the others are never worked out, as in Chromium
    std::vector<SoundNode*> order_;
    SoundControl* control_ = nullptr;
    /// Frames of the last quantum not yet handed out
    int left_ = 0;
    bool started_ = false;
};

/// Its input times its gain, frame by frame (GainNode)
class GainNode : public SoundNode {
public:
    /// @param mono takes its inputs mixed down to one channel (channelCount 1, "explicit")
    explicit GainNode(SoundGraph& graph, float initial = 1.0f, bool mono = false);
    Param gain;

private:
    void process() override;
    void processParamsOnly() override;
    int mostChannels() const override { return mono_ ? 1 : 2; }
    std::array<float, kQuantum> values_{};
    bool mono_;
};

} // namespace lcd
