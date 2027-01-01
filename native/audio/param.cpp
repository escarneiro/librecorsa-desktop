#include "audio/param.hpp"

#include "audio/sound_graph.hpp"
#include "core/jsmath.hpp"

#include <algorithm>
#include <cmath>

// Ported from Chromium 157.0.8103.38's audio_param_handler.cc (Copyright 2022 The Chromium Authors, BSD-style: the
// notice is in LICENSE.chromium). The names in comments are Chromium's.

namespace lcd {

namespace {

/// Time constants after which an approach counts as there (kTimeConstantsToConverge)
constexpr double kTimeConstantsToConverge = 10.0;
/// exp(-10): how near, as a share of the value, counts as there (kSetTargetThreshold)
constexpr float kSetTargetThreshold = 4.539992976248485e-05f;

/// DiscreteTimeConstantForSampleRate; Chromium's fdlibm is V8's, as js::exp
double discreteTimeConstant(double timeConstant, double rate) {
    return 1.0 - js::exp(-1.0 / (rate * timeConstant));
}

/// HasSetTargetConverged
bool converged(float value, float target, double now, double start, double timeConstant) {
    if (now > start + kTimeConstantsToConverge * timeConstant)
        return true;
    if (target == 0.0f && std::fabs(value) < kSetTargetThreshold)
        return true;
    return target != 0.0f && std::fabs(target - value) < kSetTargetThreshold * std::fabs(value);
}

} // namespace

Param::Param(const SoundClock& clock, float initial, Rate rate, float lowest, float highest)
    : clock_(clock), intrinsic_(std::clamp(initial, lowest, highest)), lowest_(lowest), highest_(highest),
      rate_(rate) {}

void Param::set(float value) {
    if (!std::isfinite(value))
        return;
    intrinsic_ = std::clamp(value, lowest_, highest_);
    setAt(intrinsic_, clock_.now());
}

void Param::setAt(float value, double time) {
    if (!std::isfinite(value) || !(time >= 0.0) || !std::isfinite(time))
        return;
    insert({.kind = Kind::Set, .value = value, .time = std::max(time, clock_.now())});
}

void Param::setTarget(float target, double time, double timeConstant) {
    if (!std::isfinite(target) || !(time >= 0.0) || !std::isfinite(time) || !(timeConstant >= 0.0) ||
        !std::isfinite(timeConstant))
        return;
    time = std::max(time, clock_.now());
    // A time constant of 0 jumps at once
    if (timeConstant == 0.0)
        insert({.kind = Kind::Set, .value = target, .time = time});
    else
        insert({.kind = Kind::Target, .value = target, .time = time, .timeConstant = timeConstant});
}

void Param::rampTo(float value, double time) {
    insertRamp(Kind::Ramp, value, time);
}

void Param::rampByShareTo(float value, double time) {
    if (value != 0.0f)
        insertRamp(Kind::RampByShare, value, time);
}

void Param::insertRamp(Kind kind, float value, double time) {
    if (!std::isfinite(value) || !(time >= 0.0) || !std::isfinite(time))
        return;
    dropPast();
    // With nothing before it, it starts from here
    if (count_ == 0)
        insert({.kind = Kind::Set, .value = intrinsic_, .time = clock_.now()});
    insert({.kind = kind, .value = value, .time = std::max(time, clock_.now())});
}

void Param::cancelFrom(double time) {
    if (!(time >= 0.0))
        return;
    time = std::max(time, clock_.now());
    for (std::size_t i = 0; i < count_; i++)
        if (events_[i].time >= time) {
            count_ = i;
            return;
        }
}

void Param::removeOld(std::size_t count) {
    // Always leaves one
    if (count_ <= 1)
        return;
    const std::size_t remove = std::min(count, count_ - 1);
    std::move(events_.begin() + static_cast<std::ptrdiff_t>(remove),
              events_.begin() + static_cast<std::ptrdiff_t>(count_), events_.begin());
    count_ -= remove;
}

bool Param::isCurrent(std::size_t index, std::int64_t frame) const {
    if (index + 1 >= count_)
        return true;
    const double sampleRate = clock_.sampleRate;
    const auto current = static_cast<double>(frame);
    if (events_[index + 1].time * sampleRate >= current)
        return true;
    // A value set between the last frame and this one is not skipped
    const double eventFrame = events_[index].time * sampleRate;
    return events_[index].kind == Kind::Set && eventFrame <= current && current < eventFrame + 1.0;
}

void Param::dropPast() {
    std::size_t skipped = 0;
    while (skipped < count_ && !isCurrent(skipped, clock_.frame))
        skipped++;
    if (skipped > 0)
        removeOld(skipped);
}

void Param::insert(const Event& event) {
    // Those in the past first go (InsertEvent)
    dropPast();
    if (count_ == kMostEvents)
        return;
    // After those at the same time
    std::size_t at = count_;
    if (count_ > 0 && events_[count_ - 1].time > event.time)
        at = static_cast<std::size_t>(
            std::upper_bound(events_.begin(), events_.begin() + static_cast<std::ptrdiff_t>(count_), event.time,
                             [](double time, const Event& e) { return time < e.time; }) -
            events_.begin());
    std::move_backward(events_.begin() + static_cast<std::ptrdiff_t>(at),
                       events_.begin() + static_cast<std::ptrdiff_t>(count_),
                       events_.begin() + static_cast<std::ptrdiff_t>(count_ + 1));
    events_[at] = event;
    events_[at].fresh = true;
    count_++;
}

bool Param::changing() const {
    if (!inputs_.empty())
        return true;
    if (count_ == 0)
        return false;
    const double sampleRate = clock_.sampleRate;
    const double quantumEnd = static_cast<double>(clock_.frame + kQuantum) / sampleRate;
    const Event& first = events_[0];
    // Not started before the quantum ends
    if (first.time > quantumEnd && !ramps(first.kind))
        return false;
    if (count_ >= 2)
        return true;
    if (first.kind == Kind::Target)
        return first.time <= quantumEnd;
    return !(first.time < clock_.now());
}

bool Param::allInThePast(double now, float& fallback, std::span<float> values) {
    // HandleAllEventsInThePast
    const Event& last = events_[count_ - 1];
    if (!(last.time + 1.5 * kQuantum / clock_.sampleRate < now))
        return false;
    if (last.kind == Kind::Target) {
        if (!converged(fallback, last.value, now, last.time, last.timeConstant))
            return false;
        fallback = last.value;
    }
    std::fill(values.begin(), values.end(), fallback);
    removeOld(count_);
    return true;
}

float Param::ramp(std::span<float> values, const Event& from, const Event& to, std::int64_t frame,
                  float value, float before) const {
    // ProcessLinearRamp, four frames at once as Chromium does on x86
    const double sampleRate = clock_.sampleRate;
    const double length = to.time - from.time;
    const float k = length <= static_cast<double>(FLT_MIN) ? 0.0f : static_cast<float>(1.0 / length);
    const float delta = to.value - from.value;
    const std::size_t whole = values.size() / 4 * 4;
    if (!values.empty()) {
        const auto frameTime = static_cast<float>(1.0 / sampleRate);
        const auto since = static_cast<float>(static_cast<double>(frame) / sampleRate - from.time);
        const auto step =
            static_cast<float>(4.0 / sampleRate * static_cast<double>(k) * static_cast<double>(delta));
        std::array<float, 4> four{};
        for (std::size_t i = 0; i < 4; i++)
            four[i] = (frameTime * static_cast<float>(i) + since) * (k * delta) + from.value;
        for (std::size_t i = 0; i < whole; i += 4)
            for (std::size_t j = 0; j < 4; j++) {
                values[i + j] = four[j];
                four[j] += step;
            }
        value = whole > 0 ? values[whole - 1] : before;
    }
    for (std::size_t i = whole; i < values.size(); i++) {
        const double at = static_cast<double>(frame + static_cast<std::int64_t>(i)) / sampleRate - from.time;
        const auto x = static_cast<float>(at * static_cast<double>(k));
        value = from.value + x * delta;
        values[i] = value;
    }
    return value;
}

float Param::rampByShare(std::span<float> values, const Event& from, const Event& to,
                         std::int64_t frame) const {
    // ProcessExponentialRamp
    if (from.value * to.value <= 0.0f || from.time >= to.time) {
        std::fill(values.begin(), values.end(), from.value);
        return from.value;
    }
    const double sampleRate = clock_.sampleRate;
    const double length = to.time - from.time;
    const double step = js::pow(static_cast<double>(to.value / from.value), 1.0 / (length * sampleRate));
    auto value = static_cast<float>(static_cast<double>(from.value) *
                                    js::pow(static_cast<double>(to.value) / static_cast<double>(from.value),
                                            (static_cast<double>(frame) / sampleRate - from.time) / length));
    double exact = static_cast<double>(value);
    for (float& v : values) {
        value = static_cast<float>(exact);
        v = value;
        exact *= step;
    }
    if (static_cast<double>(frame) + static_cast<double>(values.size()) > to.time * sampleRate - 0.5)
        value = to.value;
    return value;
}

void Param::valuesImpl(std::int64_t start, std::int64_t end, float fallback, std::span<float> values,
                       double controlRate) {
    const double sampleRate = clock_.sampleRate;
    const std::size_t size = values.size();
    if (count_ == 0 || static_cast<double>(end) / sampleRate <= events_[0].time) {
        std::fill(values.begin(), values.end(), fallback);
        return;
    }
    // ClampNewEventsToCurrentTime
    {
        const double now = static_cast<double>(start) / sampleRate;
        bool clamped = false;
        for (std::size_t i = 0; i < count_; i++) {
            Event& event = events_[i];
            if (event.fresh && event.time < now) {
                event.time = now;
                clamped = true;
            }
            event.fresh = false;
        }
        if (clamped)
            std::stable_sort(events_.begin(), events_.begin() + static_cast<std::ptrdiff_t>(count_),
                             [](const Event& a, const Event& b) { return a.time < b.time; });
    }
    if (allInThePast(static_cast<double>(start) / sampleRate, fallback, values))
        return;

    std::int64_t currentFrame = start;
    std::size_t write = 0;
    // HandleFirstEvent: the fallback until the first event
    if (events_[0].time > static_cast<double>(start) / sampleRate) {
        std::int64_t fillEnd = end;
        const double firstFrame = std::ceil(events_[0].time * sampleRate);
        if (static_cast<double>(end) > firstFrame)
            fillEnd = static_cast<std::int64_t>(firstFrame);
        const auto fillTo = std::min(static_cast<std::size_t>(fillEnd - start), size);
        std::fill(values.begin(), values.begin() + static_cast<std::ptrdiff_t>(fillTo), fallback);
        write = fillTo;
        currentFrame += static_cast<std::int64_t>(fillTo);
    }

    float value = fallback;
    std::size_t skipped = 0;
    for (std::size_t i = 0; i < count_ && write < size; i++) {
        if (!isCurrent(i, currentFrame)) {
            skipped++;
            continue;
        }
        Event& event = events_[i];
        const Kind next = i + 1 < count_ ? events_[i + 1].kind : Kind::Set;
        if (event.kind == Kind::Target && ramps(next)) {
            // ProcessSetTargetFollowedByRamp: the ramp starts from wherever the approach has come to
            const auto current = static_cast<double>(currentFrame);
            if (std::fabs(2.0 * sampleRate * event.time - 2.0 * current + 1.0) <= 1.0)
                value = static_cast<float>(
                    event.value + (value - event.value) *
                                      js::exp(-(current / sampleRate - event.time) / event.timeConstant));
            else
                value += (event.value - value) *
                         static_cast<float>(discreteTimeConstant(event.timeConstant, controlRate));
            event = {.kind = Kind::Set, .value = value, .time = current / sampleRate, .fresh = false};
        }
        const double time1 = event.time;
        const double time2 = i + 1 < count_ ? events_[i + 1].time : static_cast<double>(end) / sampleRate + 1.0;
        const std::int64_t fillEndFrame = static_cast<double>(end) > time2 * sampleRate
                                              ? static_cast<std::int64_t>(std::ceil(time2 * sampleRate))
                                              : end;
        const auto fillTo = std::min(static_cast<std::size_t>(fillEndFrame - start), size);
        if (fillTo < write)
            continue;
        if (ramps(next)) {
            const std::span<float> part = values.subspan(write, fillTo - write);
            value = next == Kind::Ramp ? ramp(part, event, events_[i + 1], currentFrame, value,
                                              write > 0 ? values[write - 1] : value)
                                       : rampByShare(part, event, events_[i + 1], currentFrame);
            currentFrame += static_cast<std::int64_t>(part.size());
            write = fillTo;
            continue;
        }
        if (event.kind != Kind::Target) {
            currentFrame = fillEndFrame;
            value = event.value;
            std::fill(values.begin() + static_cast<std::ptrdiff_t>(write),
                      values.begin() + static_cast<std::ptrdiff_t>(fillTo), value);
            write = fillTo;
            continue;
        }
        // ProcessSetTarget, in float as Chromium 157 does
        const float target = event.value;
        const auto timeConstant = static_cast<float>(event.timeConstant);
        const auto c = static_cast<float>(discreteTimeConstant(timeConstant, controlRate));
        const double rampStart = time1 * sampleRate;
        const auto current = static_cast<double>(currentFrame);
        if (rampStart <= current && current < rampStart + 1.0) {
            // Its first frame: from the value at its own time, if that falls between frames
            value = static_cast<float>(target + (value - target) * js::exp(-(current / sampleRate - time1) /
                                                                            static_cast<double>(timeConstant)));
        } else {
            value += (target - value) * c;
        }
        if (converged(value, target, current / sampleRate, time1, timeConstant)) {
            currentFrame += static_cast<std::int64_t>(fillTo - write);
            std::fill(values.begin() + static_cast<std::ptrdiff_t>(write),
                      values.begin() + static_cast<std::ptrdiff_t>(fillTo), target);
            write = fillTo;
            continue;
        }
        // Four frames at once, as Chromium does on x86
        if (fillTo > write) {
            const float c0 = c;
            const float c1 = c0 * (2.0f - c0);
            const float c2 = c0 * ((c0 - 3.0f) * c0 + 3.0f);
            const float c3 = c0 * (c0 * ((4.0f - c0) * c0 - 6.0f) + 4.0f);
            const std::array<float, 4> steps{0.0f, c0, c1, c2};
            const std::size_t whole = write + ((fillTo - write) / 4) * 4;
            for (; write < whole; write += 4) {
                const float delta = target - value;
                for (std::size_t k = 0; k < 4; k++)
                    values[write + k] = value + delta * steps[k];
                value += delta * c3;
            }
        }
        // Then frame by frame
        for (; write < fillTo; write++) {
            values[write] = value;
            value += (target - value) * c;
        }
        if (write >= 1)
            value = values[write - 1];
        currentFrame = fillEndFrame;
    }
    if (skipped > 0)
        removeOld(skipped);
    std::fill(values.begin() + static_cast<std::ptrdiff_t>(write), values.end(), value);
}

float Param::valuesFor(std::int64_t start, std::int64_t end, float fallback, std::span<float> values,
                       double controlRate) {
    valuesImpl(start, end, fallback, values, controlRate);
    for (float& v : values)
        v = std::clamp(v, lowest_, highest_);
    return values.back();
}

void Param::addInputs(std::span<float> values) const {
    if (inputs_.empty())
        return;
    for (const SoundNode* input : inputs_) {
        const Bus& from = input->output();
        if (from.silent)
            continue;
        for (std::size_t i = 0; i < values.size(); i++) {
            if (from.channels == 1) {
                values[i] += from.data[0][i];
            } else {
                // One side after the other, as Chromium adds them
                values[i] += 0.5f * from.data[0][i];
                values[i] += 0.5f * from.data[1][i];
            }
        }
    }
    for (float& v : values)
        v = std::clamp(v, lowest_, highest_);
}

void Param::compute(std::span<float> values) {
    if (values.empty())
        return;
    if (rate_ == Rate::Control) {
        std::fill(values.begin(), values.end(), finalValue());
        return;
    }
    // CalculateTimelineValues: the time line at the sample rate
    const std::int64_t start = clock_.frame;
    intrinsic_ = std::clamp(
        valuesFor(start, start + static_cast<std::int64_t>(values.size()), intrinsic_, values, clock_.sampleRate),
        lowest_, highest_);
    addInputs(values);
}

float Param::finalValue() {
    // ValueForContextTime: one frame's value, the time line stepping a quantum at a time
    float value = intrinsic_;
    if (count_ > 0 && !(clock_.now() < events_[0].time)) {
        const std::int64_t start = clock_.frame;
        std::array<float, 1> one{};
        value = valuesFor(start, start + 1, intrinsic_, one, clock_.sampleRate / kQuantum);
    }
    intrinsic_ = std::clamp(value, lowest_, highest_);
    addInputs(std::span(&value, 1));
    return value;
}

} // namespace lcd
