#pragma once

// A value that a sound node plays by, changed over time as a Web Audio AudioParam is: set at a moment, eased
// towards a target with a time constant, or brought to one by a moment. The timeline is Chromium's
// (third_party/blink/renderer/modules/webaudio/ audio_param_handler.cc) step for step, so the web version's
// car sound plays the same here: its rounding of times to frames, its float shortcuts on x86, and its one
// value a quantum for k-rate reads. Curves are left out: no sound here has one.

#include <array>
#include <cfloat>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace lcd {

struct Bus;
class SoundNode;

/// Frames a sound graph works out at once, as Web Audio's render quantum
constexpr int kQuantum = 128;

/// Where a graph is in time: the first frame of the quantum being worked out (or of the next one, between quanta)
struct SoundClock {
    std::int64_t frame = 0;
    double sampleRate = 48'000.0;
    double now() const { return static_cast<double>(frame) / sampleRate; }
};

class Param {
public:
    /// a-rate: a value for every frame; k-rate: one for each quantum, at its start
    enum class Rate { Audio, Control };

    Param(const SoundClock& clock, float initial, Rate rate = Rate::Audio, float lowest = -FLT_MAX,
          float highest = FLT_MAX);
    Param(const Param&) = delete;
    Param& operator=(const Param&) = delete;

    /// As Web Audio's `param.value = v`: its value at once, and from now on unless events say otherwise
    void set(float value);
    /// setValueAtTime
    void setAt(float value, double time);
    /// setTargetAtTime: from `time` on, towards `target`, by e to 1 every `timeConstant` seconds
    void setTarget(float target, double time, double timeConstant);
    /// linearRampToValueAtTime: evenly from the event before, or from now, to `value` at `time`
    void rampTo(float value, double time);
    /// exponentialRampToValueAtTime: by the same share each moment. Neither end may be 0
    void rampByShareTo(float value, double time);
    /// cancelScheduledValues: the events at `time` (or now, if later) and after are dropped
    void cancelFrom(double time);
    /// As a new param: `initial`, with no events
    void reset(float initial) {
        intrinsic_ = initial;
        count_ = 0;
    }
    /// Its value as the web version reads `param.value` from its own thread: the last one worked out, or set
    float value() const { return intrinsic_; }

    // For the nodes, during a quantum

    /// The nodes whose sound is added to its value (SoundNode::connect)
    std::span<SoundNode* const> inputs() const { return inputs_; }
    /// It changes within this quantum, or might (HasSampleAccurateValues)
    bool changing() const;
    bool audioRate() const { return rate_ == Rate::Audio; }
    /// Its values for the quantum: each frame's if a-rate, else its one value (CalculateSampleAccurateValues)
    void compute(std::span<float> values);
    /// Its one value for the quantum (FinalValue, or Value on the sound thread). Each call moves an approach on.
    float finalValue();

private:
    friend class SoundNode;
    enum class Kind : std::uint8_t { Set, Target, Ramp, RampByShare };
    struct Event {
        Kind kind = Kind::Set;
        float value = 0.0f;
        double time = 0.0;
        double timeConstant = 0.0;
        /// Added since it was last worked out: its time is put back to now if it has passed
        bool fresh = true;
    };
    /// Far more than the car's sound ever has waiting on one value; past that the newest are dropped
    static constexpr std::size_t kMostEvents = 256;

    void insert(const Event& event);
    void insertRamp(Kind kind, float value, double time);
    static bool ramps(Kind kind) { return kind == Kind::Ramp || kind == Kind::RampByShare; }
    void removeOld(std::size_t count);
    /// The events that no longer matter
    void dropPast();
    bool isCurrent(std::size_t index, std::int64_t frame) const;
    /// ValuesForFrameRange: fills `values` for [start, end) from `fallback`, and gives the last value, clamped
    float valuesFor(std::int64_t start, std::int64_t end, float fallback, std::span<float> values, double controlRate);
    void valuesImpl(std::int64_t start, std::int64_t end, float fallback, std::span<float> values,
                    double controlRate);
    /// Fills `values`, the first of them at `frame`, on the way between two events; gives the last value
    float ramp(std::span<float> values, const Event& from, const Event& to, std::int64_t frame, float value,
               float before) const;
    float rampByShare(std::span<float> values, const Event& from, const Event& to, std::int64_t frame) const;
    /// The inputs' sound added to the first values, all in one channel, and kept in its limits
    void addInputs(std::span<float> values) const;
    bool allInThePast(double now, float& fallback, std::span<float> values);

    const SoundClock& clock_;
    float intrinsic_;
    float lowest_;
    float highest_;
    Rate rate_;
    std::array<Event, kMostEvents> events_{};
    std::size_t count_ = 0;
    std::vector<SoundNode*> inputs_;
};

} // namespace lcd
