#pragma once

// The sound nodes the car's sound is made of, as Chromium plays them: a biquad filter, an oscillator, a
// buffer played in a loop, a stereo panner, and the dynamics compressor

#include "audio/sound_buffer.hpp"
#include "audio/sound_graph.hpp"

#include <array>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

namespace lcd {

/// BiquadFilterNode, as Chromium's biquad_filter_handler.cc and platform/audio/biquad.cc
class BiquadNode : public SoundNode {
public:
    enum class Type { Lowpass, Highpass, Bandpass, Lowshelf, Highshelf, Peaking, Notch, Allpass };

    BiquadNode(SoundGraph& graph, Type type, float frequency = 350.0f, float q = 1.0f, float gain = 0.0f);
    /// Hz
    Param frequency;
    /// The resonance: in dB for the low- and high-pass, a plain Q for the others
    Param q;
    /// dB, for the shelves and the peak
    Param gain;

    /// Between quanta. Another one starts afresh
    void setType(Type type);
    /// As a new one: nothing of what it heard rings on
    void renew();

private:
    struct Coefficients {
        double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0;
    };
    struct State {
        double x1 = 0.0, x2 = 0.0, y1 = 0.0, y2 = 0.0;
    };

    void process() override;
    void processParamsOnly() override;
    double tail() const override { return tail_; }
    Coefficients coefficients(float hz, float resonance, float dB) const;
    /// Seconds until its response to an impulse is below 1/32768 (BiquadCoefficients::TailFrame)
    double tailOf(const Coefficients& k) const;

    Type type_;
    int channels_ = 0;
    std::array<State, 2> state_{};
    std::array<float, kQuantum> frequencies_{};
    std::array<float, kQuantum> qs_{};
    std::array<float, kQuantum> gains_{};
    std::array<Coefficients, kQuantum> each_{};
    /// each_ holds a set of coefficients for every frame, not one for all
    bool perFrame_ = false;
    std::array<float, 3> previous_{};
    bool justReset_ = true;
    double tail_ = 0.0;
};

/// A sound that starts and stops at set times (AudioScheduledSourceNode)
class ScheduledSource : public SoundNode {
public:
    using SoundNode::SoundNode;
    /// Plays from `time` (s, or now if later); once, as a Web Audio source starts once
    void start(double time);
    /// Ends at `time` (s)
    void stop(double time);
    bool playing() const { return state_ == State::Scheduled || state_ == State::Playing; }
    bool finished() const { return state_ == State::Finished; }

protected:
    enum class State { Unscheduled, Scheduled, Playing, Finished };
    /// UpdateSchedulingInfo: the part of this quantum it sounds in, [from, from + count), and how far its true
    /// start falls before its first frame (frames, 0 or less). Silences the rest of `out_`.
    struct Span {
        int from = 0;
        int count = 0;
        double startOffset = 0.0;
    };
    Span scheduled();
    bool silenceCarriesOn() const override { return !playing(); }

    State state_ = State::Unscheduled;
    double startTime_ = 0.0;
    double stopTime_ = -1.0;
};

struct WaveTables;

/// createPeriodicWave: a shape of one's own by its partials from the first on (how much of each cosine, and
/// of each sine), made as loud as a sine. As many of the one as of the other
std::shared_ptr<const WaveTables> wavesOf(SoundGraph& graph, std::span<const float> cosines,
                                          std::span<const float> sines);

/// OscillatorNode, read from Chromium's wave tables
class OscillatorNode : public ScheduledSource {
public:
    enum class Shape { Sine, Triangle };
    explicit OscillatorNode(SoundGraph& graph, float frequency = 440.0f, Shape shape = Shape::Sine);
    OscillatorNode(SoundGraph& graph, float frequency, std::shared_ptr<const WaveTables> waves);
    /// Hz
    Param frequency;

    /// Ready to be started again, as a new one of the same shape: at 440 Hz
    void renew();

private:
    void process() override;
    bool silenceCarriesOn() const override { return !playing() || finished(); }

    std::shared_ptr<const WaveTables> table_;
    std::array<float, kQuantum> increments_{};
    double readIndex_ = 0.0;
};

/// AudioBufferSourceNode, played as Chromium's audio_buffer_source_handler.cc: linear interpolation, the rate
/// taken once a quantum, a loop over the whole buffer
class BufferSourceNode : public ScheduledSource {
public:
    BufferSourceNode(SoundGraph& graph, std::shared_ptr<const SoundBuffer> buffer);
    /// Plays the buffer over and over
    bool loop = false;
    /// 1 its own pitch; k-rate
    Param playbackRate;

    /// `start(when, offset)`: from `offset` seconds into the buffer
    void startAt(double time, double offset = 0.0);
    /// Ready to be started again with another buffer, as the new source the web version would make (a new
    /// one's playbackRate is 1 and its loop off)
    void renew(std::shared_ptr<const SoundBuffer> buffer);

private:
    void process() override;
    bool render(const Span& span);

    std::shared_ptr<const SoundBuffer> buffer_;
    double readIndex_ = 0.0;
};

/// StereoPannerNode: from the left (-1) to the right (1), equally loud all the way
class StereoPannerNode : public SoundNode {
public:
    explicit StereoPannerNode(SoundGraph& graph, float pan = 0.0f);
    Param pan;

private:
    void process() override;
    void processParamsOnly() override;
    std::array<float, kQuantum> values_{};
};

/// DynamicsCompressorNode, Chromium's compressor (audio/compressor.cpp). Its settings are fixed while it plays.
class CompressorNode : public SoundNode {
public:
    struct Settings {
        float threshold = -24.0f;
        float knee = 30.0f;
        float ratio = 12.0f;
        float attack = 0.003f;
        float release = 0.25f;
    };
    CompressorNode(SoundGraph& graph, Settings settings);
    ~CompressorNode() override;

private:
    void process() override;
    double latency() const override;
    double tail() const override;
    struct Kernel;
    std::unique_ptr<Kernel> kernel_;
};

} // namespace lcd
