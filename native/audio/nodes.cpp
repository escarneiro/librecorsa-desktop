#include "audio/nodes.hpp"

#include "audio/compressor.hpp"
#include "core/jsmath.hpp"

#include <algorithm>
#include <cmath>
#include <complex>
#include <limits>
#include <mutex>
#include <numbers>

// Ported from Chromium 157.0.8103.38's biquad.cc (Copyright (C) 2010 Google Inc.), biquad_filter_handler.cc,
// audio_scheduled_source_handler.cc, oscillator_handler.cc and audio_buffer_source_handler.cc
// (Copyright 2022 The Chromium Authors) and periodic_wave_handler.cc (Copyright 2026 The Chromium Authors)
// and stereo_panner.cc, all BSD-style: the notices are in LICENSE.chromium. The names in comments are
// Chromium's.

namespace lcd {

/// Chromium's wave tables (periodic_wave_handler.cc) for one shape at one sample rate: 4096 entries up
/// to 88.2 kHz, with fewer partials the higher the pitch
struct WaveTables {
    unsigned size = 4096;
    unsigned ranges = 36;
    float lowestFundamental = 0.0f;
    float rateScale = 0.0f;
    float sampleRate = 0.0f;
    /// Those that differ, and which of them each range of pitch reads
    std::vector<std::vector<float>> tables;
    std::vector<std::size_t> ofRange;

    /// The shape's partials from the first on: how much of each cosine and sine
    WaveTables(float rate, std::span<const float> cosines, std::span<const float> sines) : sampleRate(rate) {
        size = sizeAt(rate);
        ranges = static_cast<unsigned>(std::lround(3.0f * std::log2(static_cast<float>(size))));
        lowestFundamental = sampleRate / static_cast<float>(size);
        rateScale = static_cast<float>(size) / sampleRate;
        const auto given = std::min<unsigned>(static_cast<unsigned>(sines.size()), size / 2 - 1);
        std::vector<unsigned> partials(ranges);
        for (unsigned r = 0; r < ranges; r++) {
            const float centsToCull = static_cast<float>(r) * 400.0f;
            const auto culling = static_cast<float>(std::pow(2.0, -centsToCull / 1200.0f));
            partials[r] = std::min(given, static_cast<unsigned>(culling * static_cast<float>(size / 2)));
        }
        // Chromium makes each by an inverse FFT; this adds the partials up, from the range with the fewest on
        std::vector<double> sine(size);
        for (unsigned k = 0; k < size; k++)
            sine[k] = std::sin(2.0 * std::numbers::pi * k / size);
        std::vector<double> sum(size, 0.0);
        ofRange.resize(ranges);
        unsigned added = 0;
        for (unsigned r = ranges; r-- > 0;) {
            const bool more = tables.empty() || partials[r] > added;
            for (; added < partials[r]; added++) {
                const double a = cosines.empty() ? 0.0 : static_cast<double>(cosines[added]);
                const double b = static_cast<double>(sines[added]);
                if (a == 0.0 && b == 0.0)
                    continue;
                const unsigned n = added + 1;
                for (unsigned k = 0; k < size; k++) {
                    const unsigned at = (n * k) & (size - 1);
                    sum[k] += b * sine[at] + a * sine[(at + size / 4) & (size - 1)];
                }
            }
            if (more)
                tables.emplace_back(sum.begin(), sum.end());
            ofRange[r] = tables.size() - 1;
        }
        // As loud as the fullest at its loudest
        double most = 0.0;
        for (double v : sum)
            most = std::max(most, std::abs(v));
        const double scale = most > 0.0 ? 1.0 / most : 0.5;
        for (auto& table : tables)
            for (float& v : table)
                v = static_cast<float>(v * scale);
    }

    static unsigned sizeAt(float rate) { return rate <= 24000.0f ? 2048 : rate <= 88200.0f ? 4096 : 16384; }

    /// WaveDataForFundamentalFrequency: the table with fewer partials, that with more, and the share between
    /// them
    struct Pick {
        const float* lower = nullptr;
        const float* higher = nullptr;
        float factor = 0.0f;
    };
    Pick pick(float fundamental) const {
        fundamental = std::fabs(fundamental);
        const float ratio = fundamental > 0.0f ? fundamental / lowestFundamental : 0.5f;
        const float cents = std::log2(ratio) * 1200.0f;
        const float pitchRange = std::clamp(1.0f + cents / 400.0f, 0.0f, static_cast<float>(ranges - 1));
        const auto index1 = static_cast<unsigned>(pitchRange);
        const unsigned index2 = index1 < ranges - 1 ? index1 + 1 : index1;
        return {tables[ofRange[index2]].data(), tables[ofRange[index1]].data(),
                pitchRange - static_cast<float>(index1)};
    }
};

namespace {

constexpr double kPi = std::numbers::pi;
/// The fastest a buffer is played (kMaxRate)
constexpr double kMostRate = 1024.0;
/// The longest a filter keeps sounding (kMaxTailTime, s)
constexpr double kMostTail = 30.0;

/// Chromium's own 10^x: e^(x ln 10) through fdlibm::expf, so in float
double pow10(double x) {
    return static_cast<float>(js::exp(static_cast<float>(x * std::numbers::ln10)));
}

float clampToFloat(double x) {
    return static_cast<float>(
        std::clamp(x, static_cast<double>(std::numeric_limits<float>::lowest()),
                   static_cast<double>(std::numeric_limits<float>::max())));
}

/// TimeToSampleFrame: rounded at 1024 times the rate first, so that k / rate * rate gives k back
double frameOfTime(double time, double sampleRate) {
    constexpr double kOversample = 1024.0;
    return std::round(time * sampleRate * kOversample) / kOversample;
}

std::int64_t frameAtOrAfter(double time, double sampleRate) {
    return static_cast<std::int64_t>(std::ceil(frameOfTime(time, sampleRate)));
}

constexpr float kInterpolate2Point = 0.3f;
constexpr float kInterpolate3Point = 0.16f;

/// DoInterpolation
float interpolate(const WaveTables& table, double readIndex, float increment, const WaveTables::Pick& pick) {
    const unsigned mask = table.size - 1;
    double lower = 0.0;
    double higher = 0.0;
    unsigned index0 = static_cast<unsigned>(readIndex);
    if (increment >= kInterpolate2Point) {
        const double factor = static_cast<float>(readIndex) - static_cast<float>(index0);
        const unsigned index2 = (index0 + 1) & mask;
        index0 &= mask;
        higher = (1 - factor) * pick.higher[index0] + factor * pick.higher[index2];
        lower = (1 - factor) * pick.lower[index0] + factor * pick.lower[index2];
    } else if (increment >= kInterpolate3Point) {
        const double t = readIndex - index0;
        const std::array<double, 3> a{0.5 * t * (t - 1), 1 - t * t, 0.5 * t * (t + 1)};
        for (int k = -1; k <= 1; k++) {
            const unsigned i = (index0 + static_cast<unsigned>(k)) & mask;
            lower += a[static_cast<std::size_t>(k + 1)] * pick.lower[i];
            higher += a[static_cast<std::size_t>(k + 1)] * pick.higher[i];
        }
    } else {
        const double t = readIndex - index0;
        const double t2 = t * t;
        const std::array<double, 5> a{t * (t2 - 1) * (t - 2) / 24, -t * (t - 1) * (t2 - 4) / 6,
                                      (t2 - 1) * (t2 - 4) / 4, -t * (t + 1) * (t2 - 4) / 6,
                                      t * (t2 - 1) * (t + 2) / 24};
        for (int k = -2; k <= 2; k++) {
            const unsigned i = (index0 + static_cast<unsigned>(k)) & mask;
            lower += a[static_cast<std::size_t>(k + 2)] * pick.lower[i];
            higher += a[static_cast<std::size_t>(k + 2)] * pick.higher[i];
        }
    }
    return static_cast<float>((1 - pick.factor) * higher + pick.factor * lower);
}

} // namespace

// Biquad

BiquadNode::BiquadNode(SoundGraph& graph, Type type, float frequencyHz, float resonance, float dB)
    : SoundNode(graph), frequency(graph.clock(), frequencyHz, Param::Rate::Audio, 0.0f,
                                  static_cast<float>(graph.sampleRate() / 2)),
      q(graph.clock(), resonance), gain(graph.clock(), dB, Param::Rate::Audio, -FLT_MAX, 1541.0f), type_(type) {}

BiquadNode::Coefficients BiquadNode::coefficients(float hz, float resonance, float dB) const {
    using C = Coefficients;
    const auto normalized = [](double b0, double b1, double b2, double a0, double a1, double a2) {
        // SetNormalizedCoefficients
        const double inverse = 1 / a0;
        return C{b0 * inverse, b1 * inverse, b2 * inverse, a1 * inverse, a2 * inverse};
    };
    const C one = normalized(1, 0, 0, 1, 0, 0);
    const C none = normalized(0, 0, 0, 1, 0, 0);
    // NormalizeFrequency, with no detune
    const double nyquist = 0.5 * graph_.sampleRate();
    double f = hz / nyquist;
    double qq = resonance;
    const double gainDb = dB;
    switch (type_) {
    case Type::Lowpass:
    case Type::Highpass: {
        const bool low = type_ == Type::Lowpass;
        f = std::clamp(f, 0.0, 1.0);
        if (f == 1)
            return low ? one : none;
        if (!(f > 0))
            return low ? none : one;
        qq = pow10(qq / 20);
        const double theta = kPi * f;
        const double alpha = js::sin(theta) / (2 * qq);
        const double cosw = js::cos(theta);
        const double beta = low ? (1 - cosw) / 2 : (1 + cosw) / 2;
        return normalized(beta, low ? 2 * beta : -2 * beta, beta, 1 + alpha, -2 * cosw, 1 - alpha);
    }
    case Type::Lowshelf:
    case Type::Highshelf: {
        const bool low = type_ == Type::Lowshelf;
        f = std::clamp(f, 0.0, 1.0);
        const double a = pow10(gainDb / 40);
        if (f == 1)
            return low ? normalized(a * a, 0, 0, 1, 0, 0) : one;
        if (!(f > 0))
            return low ? one : normalized(a * a, 0, 0, 1, 0, 0);
        const double w0 = kPi * f;
        const double s = 1; // filter slope (1 is max value)
        const double alpha = 0.5 * js::sin(w0) * std::sqrt((a + 1 / a) * (1 / s - 1) + 2);
        const double k = js::cos(w0);
        const double k2 = 2 * std::sqrt(a) * alpha;
        const double aPlusOne = a + 1;
        const double aMinusOne = a - 1;
        if (low)
            return normalized(a * (aPlusOne - aMinusOne * k + k2), 2 * a * (aMinusOne - aPlusOne * k),
                              a * (aPlusOne - aMinusOne * k - k2), aPlusOne + aMinusOne * k + k2,
                              -2 * (aMinusOne + aPlusOne * k), aPlusOne + aMinusOne * k - k2);
        return normalized(a * (aPlusOne + aMinusOne * k + k2), -2 * a * (aMinusOne + aPlusOne * k),
                          a * (aPlusOne + aMinusOne * k - k2), aPlusOne - aMinusOne * k + k2,
                          2 * (aMinusOne - aPlusOne * k), aPlusOne - aMinusOne * k - k2);
    }
    case Type::Peaking: {
        f = std::clamp(f, 0.0, 1.0);
        qq = std::max(0.0, qq);
        const double a = pow10(gainDb / 40);
        if (!(f > 0 && f < 1))
            return one;
        if (!(qq > 0))
            return normalized(a * a, 0, 0, 1, 0, 0);
        const double w0 = kPi * f;
        const double alpha = js::sin(w0) / (2 * qq);
        const double k = js::cos(w0);
        return normalized(1 + alpha * a, -2 * k, 1 - alpha * a, 1 + alpha / a, -2 * k, 1 - alpha / a);
    }
    case Type::Allpass:
    case Type::Notch: {
        const bool all = type_ == Type::Allpass;
        f = std::clamp(f, 0.0, 1.0);
        qq = std::max(0.0, qq);
        if (!(f > 0 && f < 1))
            return one;
        if (!(qq > 0))
            return all ? normalized(-1, 0, 0, 1, 0, 0) : none;
        const double w0 = kPi * f;
        const double alpha = js::sin(w0) / (2 * qq);
        const double k = js::cos(w0);
        if (all)
            return normalized(1 - alpha, -2 * k, 1 + alpha, 1 + alpha, -2 * k, 1 - alpha);
        return normalized(1, -2 * k, 1, 1 + alpha, -2 * k, 1 - alpha);
    }
    case Type::Bandpass: {
        f = std::max(0.0, f);
        qq = std::max(0.0, qq);
        if (!(f > 0 && f < 1))
            return none;
        if (!(qq > 0))
            return one;
        const double w0 = kPi * f;
        const double alpha = js::sin(w0) / (2 * qq);
        const double k = js::cos(w0);
        return normalized(alpha, 0, -alpha, 1 + alpha, -2 * k, 1 - alpha);
    }
    }
    return one;
}

void BiquadNode::setType(Type type) {
    if (type == type_)
        return;
    type_ = type;
    state_ = {};
    justReset_ = true;
}

void BiquadNode::renew() {
    channels_ = 0;
    state_ = {};
    justReset_ = true;
    tail_ = 0.0;
}

double BiquadNode::tailOf(const Coefficients& k) const {
    constexpr double kMaxTailAmplitude = 1 / 32768.0;
    const double sampleRate = graph_.sampleRate();
    const double maxFrame = kMostTail * sampleRate;
    if (!std::isfinite(k.a1) || !std::isfinite(k.a2) || !std::isfinite(k.b0) || !std::isfinite(k.b1) ||
        !std::isfinite(k.b2))
        return 0.0;
    double tailFrame = 0;
    const double discrim = k.a1 * k.a1 - 4 * k.a2;
    if (discrim > 0) {
        const double rplus = (-k.a1 + std::sqrt(discrim)) / 2;
        const double rminus = (-k.a1 - std::sqrt(discrim)) / 2;
        const double r1 = std::fabs(rplus) >= std::fabs(rminus) ? rplus : rminus;
        const double r2 = k.a2 / r1;
        const double c1 = (k.b0 * r1 * r1 + k.b1 * r1 + k.b2) / (r2 - r1);
        const double c2 = (k.b0 * r2 * r2 + k.b1 * r2 + k.b2) / (r2 - r1);
        tailFrame = std::max(
            1 + js::log(kMaxTailAmplitude / (std::fabs(c1) + std::fabs(c2))) / js::log(std::fabs(r1)), 0.0);
    } else if (discrim < 0) {
        const double x = -k.a1 / 2;
        const double y = std::sqrt(-discrim) / 2;
        const std::complex<double> r1(x, y);
        const std::complex<double> r2(x, -y);
        const double r = std::hypot(x, y);
        if (r == 1) {
            tailFrame = maxFrame;
        } else {
            const double c1 = std::abs((k.b0 * r1 * r1 + k.b1 * r1 + k.b2) / (r2 - r1));
            const double c2 = std::abs((k.b0 * r2 * r2 + k.b1 * r2 + k.b2) / (r2 - r1));
            tailFrame = c1 == 0 && c2 == 0 ? 0 : 1 + js::log(kMaxTailAmplitude / (c1 + c2)) / js::log(r);
        }
    } else {
        // A repeated pole, which the car's filters never have: kept on to the longest tail, where Chromium
        // searches for the exact frame
        const double r = -k.a1 / 2;
        tailFrame = r == 0 ? 2 : maxFrame;
    }
    return std::clamp(tailFrame / sampleRate, 0.0, kMostTail);
}

void BiquadNode::process() {
    out_.channels = in_.channels;
    if (in_.channels != channels_) {
        // A new count of channels makes new filters (Initialize)
        channels_ = in_.channels;
        state_ = {};
        justReset_ = true;
    }
    bool dirty = false;
    bool sampleAccurate = false;
    if (frequency.changing() || q.changing() || gain.changing()) {
        dirty = true;
        sampleAccurate = true;
    } else if (justReset_) {
        // Snaps to exact values the first time after a reset
        dirty = true;
        justReset_ = false;
    } else {
        const std::array<float, 3> now{frequency.finalValue(), q.finalValue(), gain.finalValue()};
        if (now != previous_) {
            dirty = true;
            previous_ = now;
        }
    }
    if (dirty) {
        if (sampleAccurate) {
            frequency.compute(frequencies_);
            q.compute(qs_);
            gain.compute(gains_);
            const auto constant = [](const std::array<float, kQuantum>& v) {
                return std::all_of(v.begin(), v.end(), [&](float x) { return x == v[0]; });
            };
            const bool same = constant(frequencies_) && constant(qs_) && constant(gains_);
            const std::size_t needed = same ? 1 : static_cast<std::size_t>(kQuantum);
            perFrame_ = needed > 1;
            for (std::size_t i = 0; i < needed; i++)
                each_[i] = coefficients(frequencies_[i], qs_[i], gains_[i]);
            tail_ = tailOf(each_[needed - 1]);
        } else {
            frequencies_[0] = frequency.finalValue();
            qs_[0] = q.finalValue();
            gains_[0] = gain.finalValue();
            perFrame_ = false;
            each_[0] = coefficients(frequencies_[0], qs_[0], gains_[0]);
            tail_ = tailOf(each_[0]);
        }
    }
    for (int c = 0; c < out_.channels; c++) {
        State& s = state_[static_cast<std::size_t>(c)];
        const auto& source = in_.data[static_cast<std::size_t>(c)];
        auto& target = out_.data[static_cast<std::size_t>(c)];
        double x1 = s.x1;
        double x2 = s.x2;
        double y1 = s.y1;
        double y2 = s.y2;
        for (std::size_t i = 0; i < static_cast<std::size_t>(kQuantum); i++) {
            const Coefficients& k = each_[perFrame_ ? i : 0];
            const float x = source[i];
            const auto y = static_cast<float>(k.b0 * x + k.b1 * x1 + k.b2 * x2 - k.a1 * y1 - k.a2 * y2);
            target[i] = y;
            x2 = x1;
            x1 = x;
            y2 = y1;
            y1 = y;
        }
        // FlushDenormalFloatToZero
        const auto flush = [](double v) {
            const auto f = static_cast<float>(v);
            return std::fpclassify(f) == FP_SUBNORMAL ? 0.0 : static_cast<double>(f);
        };
        s = {flush(x1), flush(x2), flush(y1), flush(y2)};
    }
}

void BiquadNode::processParamsOnly() {
    frequency.compute(frequencies_);
    q.compute(frequencies_);
    gain.compute(frequencies_);
}

// Scheduled sources

void ScheduledSource::start(double time) {
    if (state_ != State::Unscheduled || !(time >= 0.0))
        return;
    state_ = State::Scheduled;
    startTime_ = std::max(time, clock().now());
}

void ScheduledSource::stop(double time) {
    if (state_ == State::Unscheduled || state_ == State::Finished || !(time >= 0.0))
        return;
    stopTime_ = std::max(time, clock().now());
}

ScheduledSource::Span ScheduledSource::scheduled() {
    const double rate = clock().sampleRate;
    const std::int64_t quantumStart = clock().frame;
    const std::int64_t quantumEnd = quantumStart + kQuantum;
    const std::int64_t startFrame = frameAtOrAfter(startTime_, rate);
    const bool stops = stopTime_ >= 0.0;
    const std::int64_t endFrame = stops ? frameAtOrAfter(stopTime_, rate) : 0;
    if (stops && endFrame <= quantumStart)
        state_ = State::Finished;
    if (state_ == State::Unscheduled || state_ == State::Finished || startFrame >= quantumEnd) {
        out_.zero(out_.channels);
        return {};
    }
    Span span;
    if (state_ == State::Scheduled) {
        state_ = State::Playing;
        span.startOffset = startTime_ * rate - static_cast<double>(startFrame);
    }
    span.from = static_cast<int>(std::clamp<std::int64_t>(startFrame - quantumStart, 0, kQuantum));
    span.count = kQuantum - span.from;
    if (span.count == 0) {
        out_.zero(out_.channels);
        return span;
    }
    for (int c = 0; c < out_.channels; c++)
        std::fill(out_.data[static_cast<std::size_t>(c)].begin(),
                  out_.data[static_cast<std::size_t>(c)].begin() + span.from, 0.0f);
    // Silence after it stops, and finished at once when it stops on the quantum's end
    if (stops && endFrame >= quantumStart && endFrame <= quantumEnd) {
        if (endFrame < quantumEnd) {
            const auto zeroFrom = static_cast<int>(endFrame - quantumStart);
            const int frames = kQuantum - zeroFrom;
            span.count = frames > span.count ? 0 : span.count - frames;
            for (int c = 0; c < out_.channels; c++)
                std::fill(out_.data[static_cast<std::size_t>(c)].begin() + zeroFrom,
                          out_.data[static_cast<std::size_t>(c)].end(), 0.0f);
        }
        state_ = State::Finished;
    }
    return span;
}

// Oscillator

namespace {

/// GenerateBasicWaveform's partials
std::vector<float> partialsOf(OscillatorNode::Shape shape, unsigned count) {
    std::vector<float> out(count, 0.0f);
    if (shape == OscillatorNode::Shape::Sine) {
        out[0] = 1.0f;
        return out;
    }
    for (unsigned n = 1; n <= count; n += 2) {
        const float share = 2.0f / (static_cast<float>(n) * std::numbers::pi_v<float>);
        out[n - 1] = 2.0f * (share * share) * ((((n - 1) >> 1) & 1) != 0 ? -1.0f : 1.0f);
    }
    return out;
}

/// One for each shape and rate, shared by every oscillator; made with the graph, never on the sound thread
std::shared_ptr<const WaveTables> tablesOf(OscillatorNode::Shape shape, double sampleRate) {
    static std::mutex guard;
    static std::vector<std::pair<OscillatorNode::Shape, std::shared_ptr<const WaveTables>>> made;
    const std::lock_guard lock(guard);
    const auto rate = static_cast<float>(sampleRate);
    for (const auto& [kind, tables] : made)
        if (kind == shape && tables->sampleRate == rate)
            return tables;
    const std::vector<float> sines = partialsOf(shape, WaveTables::sizeAt(rate) / 2 - 1);
    made.emplace_back(shape, std::make_shared<const WaveTables>(rate, std::span<const float>{}, sines));
    return made.back().second;
}

} // namespace

std::shared_ptr<const WaveTables> wavesOf(SoundGraph& graph, std::span<const float> cosines,
                                          std::span<const float> sines) {
    return std::make_shared<const WaveTables>(static_cast<float>(graph.sampleRate()), cosines, sines);
}

OscillatorNode::OscillatorNode(SoundGraph& graph, float hz, Shape shape)
    : OscillatorNode(graph, hz, tablesOf(shape, graph.sampleRate())) {}

OscillatorNode::OscillatorNode(SoundGraph& graph, float hz, std::shared_ptr<const WaveTables> waves)
    : ScheduledSource(graph),
      frequency(graph.clock(), hz, Param::Rate::Audio, -static_cast<float>(graph.sampleRate() / 2),
                static_cast<float>(graph.sampleRate() / 2)),
      table_(std::move(waves)) {
    out_.channels = 1;
}

void OscillatorNode::process() {
    const Span span = scheduled();
    if (span.count == 0) {
        out_.zero(1);
        return;
    }
    const WaveTables& table = *table_;
    const auto nyquist = static_cast<float>(clock().sampleRate / 2);
    const double size = table.size;
    const double inverseSize = 1.0 / size;
    double readIndex = readIndex_;
    const float rateScale = table.rateScale;

    // CalculateSampleAccuratePhaseIncrements
    const bool sampleAccurate = frequency.changing() && frequency.audioRate();
    if (sampleAccurate) {
        frequency.compute(increments_);
        for (float& increment : increments_)
            increment = std::clamp(increment, -nyquist, nyquist) * rateScale;
    } else {
        frequency.finalValue();
    }
    float hz = 0.0f;
    if (!sampleAccurate)
        hz = std::clamp(frequency.finalValue(), -nyquist, nyquist);

    auto& data = out_.data[0];
    auto at = static_cast<std::size_t>(span.from);
    if (span.startOffset < 0)
        readIndex = -span.startOffset * hz * rateScale;

    if (sampleAccurate) {
        // ProcessARate. A sound that starts within the quantum still reads its pitch from the quantum's first
        // frame on
        for (std::size_t k = 0; k < static_cast<std::size_t>(span.count); k++, at++) {
            const float increment = increments_[k];
            const WaveTables::Pick pick = table.pick(1 / rateScale * increment);
            data[at] = interpolate(table, readIndex, std::fabs(increment), pick);
            readIndex += increment;
            readIndex -= std::floor(readIndex * inverseSize) * size;
        }
    } else {
        // ProcessKRate, which reads the frequency once more
        float kHz = std::clamp(frequency.finalValue(), -nyquist, nyquist);
        const WaveTables::Pick pick = table.pick(kHz);
        const float increment = kHz * rateScale;
        if (increment >= kInterpolate2Point) {
            const unsigned mask = table.size - 1;
            double index = readIndex;
            for (std::size_t k = 0; k < static_cast<std::size_t>(span.count); k++, at++) {
                unsigned index0 = static_cast<unsigned>(index);
                const float factor = static_cast<float>(index) - static_cast<float>(index0);
                index0 &= mask;
                const unsigned index1 = (index0 + 1) & mask;
                const float lower0 = pick.lower[index0];
                const float lower1 = pick.lower[index1];
                const float higher0 = pick.higher[index0];
                const float higher1 = pick.higher[index1];
                const float higher = higher0 + factor * (higher1 - higher0);
                const float lower = lower0 + factor * (lower1 - lower0);
                data[at] = higher + pick.factor * (lower - higher);
                index += increment;
                index -= std::floor(index * inverseSize) * size;
            }
            readIndex += span.count * static_cast<double>(increment);
            readIndex -= std::floor(readIndex * inverseSize) * size;
        } else {
            for (std::size_t k = 0; k < static_cast<std::size_t>(span.count); k++, at++) {
                data[at] = interpolate(table, readIndex, std::fabs(increment), pick);
                readIndex += increment;
                readIndex -= std::floor(readIndex * inverseSize) * size;
            }
        }
    }
    readIndex_ = readIndex;
}

void OscillatorNode::renew() {
    state_ = State::Unscheduled;
    stopTime_ = -1.0;
    readIndex_ = 0.0;
    frequency.reset(440.0f);
}

// Buffer source

BufferSourceNode::BufferSourceNode(SoundGraph& graph, std::shared_ptr<const SoundBuffer> buffer)
    : ScheduledSource(graph), playbackRate(graph.clock(), 1.0f, Param::Rate::Control), buffer_(std::move(buffer)) {
    out_.channels = buffer_ && buffer_->channels.size() > 1 ? 2 : 1;
}

void BufferSourceNode::renew(std::shared_ptr<const SoundBuffer> buffer) {
    buffer_ = std::move(buffer);
    if (buffer_)
        out_.channels = buffer_->channels.size() > 1 ? 2 : 1;
    state_ = State::Unscheduled;
    stopTime_ = -1.0;
    readIndex_ = 0.0;
    loop = false;
    playbackRate.reset(1.0f);
}

void BufferSourceNode::startAt(double time, double offset) {
    if (state_ != State::Unscheduled || !(offset >= 0.0))
        return;
    start(time);
    if (!buffer_)
        return;
    // ClampGrainParameters: on a whole frame when played at its own pitch
    offset = std::clamp(offset, 0.0, buffer_->seconds());
    readIndex_ = playbackRate.value() == 1.0f ? std::round(frameOfTime(offset, buffer_->sampleRate))
                                              : offset * buffer_->sampleRate;
}

void BufferSourceNode::process() {
    if (!buffer_ || buffer_->frames() == 0) {
        out_.zero(out_.channels);
        if (state_ != State::Unscheduled)
            state_ = State::Finished;
        return;
    }
    const Span span = scheduled();
    if (span.count == 0 || !render(span))
        out_.zero(out_.channels);
}

bool BufferSourceNode::render(const Span& span) {
    // RenderFromBuffer
    const SoundBuffer& buffer = *buffer_;
    const auto length = static_cast<std::uint32_t>(buffer.frames());
    const int channels = out_.channels;
    auto write = static_cast<unsigned>(span.from);
    // The loop is the whole buffer (UpdateEffectiveLoopPoints)
    const double startFrame = 0.0;
    const double endFrame = length;
    const double delta = endFrame - startFrame;
    // ComputePlaybackRate
    const double rate = std::clamp(buffer.sampleRate / clock().sampleRate * static_cast<double>(playbackRate.finalValue()),
                                   -kMostRate, kMostRate);
    if (std::abs(rate) > delta)
        return false;
    double index = readIndex_;
    auto frames = static_cast<std::size_t>(span.count);
    if (rate >= 0) {
        if (loop && index >= endFrame) {
            index = std::min(startFrame, static_cast<double>(length - 1));
            readIndex_ = index;
        }
        if (span.startOffset < 0 && rate != 0)
            index += std::abs(span.startOffset * rate);
    } else {
        if (loop && index < startFrame) {
            index = startFrame;
            readIndex_ = index;
        }
        if (span.startOffset < 0)
            index -= std::abs(span.startOffset * rate);
        while (frames > 0 && index >= length) {
            for (int c = 0; c < channels; c++)
                out_.data[static_cast<std::size_t>(c)][write] = 0.0f;
            write++;
            index += rate;
            frames--;
        }
    }
    bool stopping = false;
    if (!loop && ((rate >= 0 && index >= length) || (rate < 0 && index < 0))) {
        index = std::clamp(index, 0.0, static_cast<double>(length));
        frames = 0;
        stopping = true;
    }
    const auto source = [&](int c) -> const std::vector<float>& {
        return buffer.channels[std::min<std::size_t>(static_cast<std::size_t>(c), buffer.channels.size() - 1)];
    };
    const auto finish = [&](unsigned from) {
        for (int c = 0; c < channels; c++)
            std::fill(out_.data[static_cast<std::size_t>(c)].begin() + from, out_.data[static_cast<std::size_t>(c)].end(),
                      0.0f);
        state_ = State::Finished;
    };
    if (rate == 1 && index == std::floor(index)) {
        // ProcessFastPath: copied as it is
        auto read = static_cast<unsigned>(index);
        const auto deltaFrames = static_cast<unsigned>(delta);
        const auto end = static_cast<unsigned>(endFrame);
        while (frames > 0) {
            const std::size_t toEnd = read < end ? end - read : 0;
            const std::size_t now = std::min(toEnd, frames);
            for (int c = 0; c < channels; c++)
                std::copy_n(source(c).begin() + read, now, out_.data[static_cast<std::size_t>(c)].begin() + write);
            write += static_cast<unsigned>(now);
            read += static_cast<unsigned>(now);
            frames -= now;
            double next = read;
            if (deltaFrames == 0) {
                state_ = State::Finished;
                break;
            }
            if (next >= end) {
                if (!loop) {
                    finish(write);
                    read = std::min(read, length);
                    break;
                }
                const double overflow = next - end;
                next = end - deltaFrames + std::fmod(overflow, static_cast<double>(deltaFrames));
            }
            read = static_cast<unsigned>(next);
        }
        index = read;
    } else {
        // ProcessInterpolatedPath
        for (std::size_t i = 0; i < frames; i++) {
            const auto read = static_cast<unsigned>(index);
            const double factor = index - read;
            unsigned read2 = read + 1;
            if (loop && read < endFrame && read2 >= endFrame) {
                double wrapped = 0.0;
                if (delta >= 1.0)
                    wrapped = index + 1.0 - delta;
                else if (delta > 0)
                    wrapped = startFrame + std::fmod(index + 1.0 - startFrame, delta);
                else
                    wrapped = startFrame;
                read2 = wrapped >= 0 ? static_cast<unsigned>(wrapped) : 0;
            } else if (read2 >= length) {
                read2 = read;
            }
            for (int c = 0; c < channels; c++) {
                const std::vector<float>& from = source(c);
                const std::size_t last = from.size() - 1;
                const std::size_t i1 = std::min<std::size_t>(read, last);
                const std::size_t i2 = std::min<std::size_t>(read2, last);
                double sample = 0.0;
                if (i1 == i2 && i1 >= 1) {
                    const double s1 = from[i1 - 1];
                    const double s2 = from[i1];
                    sample = s2 + (s2 - s1) * factor;
                } else {
                    sample = (1.0 - factor) * from[i1] + factor * from[i2];
                }
                out_.data[static_cast<std::size_t>(c)][write] = clampToFloat(sample);
            }
            write++;
            index += rate;
            if (delta <= 0) {
                state_ = State::Finished;
                break;
            }
            if (rate >= 0 && index >= endFrame) {
                if (!loop) {
                    finish(write);
                    index = std::min(index, static_cast<double>(length));
                    break;
                }
                const double overflow = index - endFrame;
                index = endFrame - delta + std::fmod(overflow, delta);
            } else if (rate < 0 && index < startFrame) {
                if (!loop) {
                    finish(write);
                    index = std::max(0.0, index);
                    break;
                }
                const double overflow = startFrame - index;
                index = startFrame + delta - std::fmod(overflow, delta);
            }
        }
    }
    if (stopping)
        finish(write);
    readIndex_ = index;
    return true;
}

// Compressor

struct CompressorNode::Kernel {
    Compressor compressor;
};

CompressorNode::CompressorNode(SoundGraph& graph, Settings settings)
    : SoundNode(graph),
      kernel_(std::make_unique<Kernel>(Kernel{Compressor(
          static_cast<float>(graph.sampleRate()),
          {settings.threshold, settings.knee, settings.ratio, settings.attack, settings.release})})) {
    out_.channels = 2;
}

CompressorNode::~CompressorNode() = default;

double CompressorNode::latency() const {
    return kernel_->compressor.latency();
}

double CompressorNode::tail() const {
    return Compressor::kTail;
}

void CompressorNode::process() {
    // Two channels always; a mono input is compressed as both
    out_.channels = 2;
    out_.data[0] = in_.data[0];
    out_.data[1] = in_.channels == 1 ? in_.data[0] : in_.data[1];
    kernel_->compressor.process(out_.data[0], out_.data[1]);
}

// Stereo panner

StereoPannerNode::StereoPannerNode(SoundGraph& graph, float initial)
    : SoundNode(graph), pan(graph.clock(), initial, Param::Rate::Audio, -1.0f, 1.0f) {
    out_.channels = 2;
}

void StereoPannerNode::process() {
    out_.channels = 2;
    const bool stereo = in_.channels > 1;
    const auto& left = in_.data[0];
    const auto& right = in_.data[stereo ? 1 : 0];
    // The turn from left to right a pan stands for, and what each side then gets
    const auto turn = [stereo](double at) {
        return (stereo ? (at <= 0.0 ? at + 1.0 : at) : at * 0.5 + 0.5) * (kPi / 2.0);
    };
    if (pan.changing() && pan.audioRate()) {
        // PanWithSampleAccurateValues
        pan.compute(values_);
        for (std::size_t i = 0; i < static_cast<std::size_t>(kQuantum); i++) {
            const double at = values_[i];
            const double l = js::cos(turn(at));
            const double r = js::sin(turn(at));
            if (!stereo) {
                out_.data[0][i] = static_cast<float>(left[i] * l);
                out_.data[1][i] = static_cast<float>(left[i] * r);
            } else if (at <= 0.0) {
                out_.data[0][i] = static_cast<float>(left[i] + right[i] * l);
                out_.data[1][i] = static_cast<float>(right[i] * r);
            } else {
                out_.data[0][i] = static_cast<float>(left[i] * l);
                out_.data[1][i] = static_cast<float>(right[i] + left[i] * r);
            }
        }
        return;
    }
    // PanToTargetValue
    const double at = pan.finalValue();
    const auto l = static_cast<float>(js::cos(turn(at)));
    const auto r = static_cast<float>(js::sin(turn(at)));
    for (std::size_t i = 0; i < static_cast<std::size_t>(kQuantum); i++) {
        if (!stereo) {
            out_.data[0][i] = left[i] * l;
            out_.data[1][i] = left[i] * r;
        } else if (at <= 0.0) {
            out_.data[0][i] = left[i] + right[i] * l;
            out_.data[1][i] = right[i] * r;
        } else {
            out_.data[0][i] = left[i] * l;
            out_.data[1][i] = right[i] + left[i] * r;
        }
    }
}

void StereoPannerNode::processParamsOnly() {
    pan.compute(values_);
}

} // namespace lcd
