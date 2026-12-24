#include "audio/shaper.hpp"

#include <algorithm>
#include <cmath>
#include <complex>
#include <numbers>

// The wave shaper and its half-band filters are ported from Chromium's wave_shaper_dsp_kernel.cc,
// up_sampler.cc and down_sampler.cc, the panner from stereo_panner.cc (Copyright The Chromium Authors,
// BSD-style: the notice is in LICENSE.chromium)

namespace lcd {

namespace {

constexpr double kPi = std::numbers::pi;
constexpr auto kFrames = static_cast<std::size_t>(kQuantum);

/// A Blackman window at `x`, 0 to 1
double window(double x) {
    constexpr double alpha = 0.16;
    return 0.5 * (1.0 - alpha) - 0.5 * std::cos(2.0 * kPi * x) + 0.5 * alpha * std::cos(4.0 * kPi * x);
}

double sinc(double s) {
    return s == 0.0 ? 1.0 : std::sin(s) / s;
}

/// A Fourier transform in place, for a power of two
class Fourier {
public:
    using Number = std::complex<float>;

    explicit Fourier(std::size_t size) : turns_(size / 2), order_(size) {
        for (std::size_t i = 0; i < size / 2; i++) {
            const double angle = -2.0 * kPi * static_cast<double>(i) / static_cast<double>(size);
            turns_[i] = {static_cast<float>(std::cos(angle)), static_cast<float>(std::sin(angle))};
        }
        for (std::size_t i = 1; i < size; i++)
            order_[i] = (order_[i / 2] / 2) | ((i & 1) != 0 ? size / 2 : 0);
    }

    void run(std::vector<Number>& data) const noexcept {
        const std::size_t size = data.size();
        for (std::size_t i = 0; i < size; i++)
            if (i < order_[i])
                std::swap(data[i], data[order_[i]]);
        for (std::size_t half = 1; half < size; half *= 2) {
            const std::size_t stride = size / (2 * half);
            for (std::size_t from = 0; from < size; from += 2 * half)
                for (std::size_t k = 0; k < half; k++) {
                    const Number a = data[from + k];
                    const Number b = times(data[from + k + half], turns_[k * stride]);
                    data[from + k] = a + b;
                    data[from + k + half] = a - b;
                }
        }
    }

    /// Without the checks for infinity that std::complex makes
    static Number times(Number a, Number b) noexcept {
        return {a.real() * b.real() - a.imag() * b.imag(), a.real() * b.imag() + a.imag() * b.real()};
    }

private:
    std::vector<Number> turns_;
    std::vector<std::size_t> order_;
};

} // namespace

// Wave shaper

WaveShaperNode::WaveShaperNode(SoundGraph& graph, std::vector<float> curve, Oversample oversample)
    : SoundNode(graph), curve_(std::move(curve)), oversample_(oversample) {
    for (std::size_t i = 0; i < kUpTaps; i++) {
        // Half a sample off: the frames between those it is given
        const double at = static_cast<double>(i) + 0.5;
        const double half = static_cast<double>(kUpTaps) / 2.0;
        upKernel_[i] =
            static_cast<float>(sinc(kPi * (at - half)) * window(at / static_cast<double>(kUpTaps)));
    }
    for (std::size_t i = 0; i < kDownTaps; i++) {
        const double at = static_cast<double>(2 * i + 1);
        const double size = 2.0 * static_cast<double>(kDownTaps);
        downKernel_[i] = static_cast<float>(0.5 * sinc(0.5 * kPi * (at - size / 2.0)) * window(at / size));
    }
}

double WaveShaperNode::latency() const {
    return oversample_ == Oversample::None ? 0.0 : 128.0 / clock().sampleRate;
}

float WaveShaperNode::shaped(float x) const {
    const double last = static_cast<double>(curve_.size() - 1);
    const double at = 0.5 * (static_cast<double>(x) + 1.0) * last;
    if (!(at >= 0.0))
        return curve_.front();
    if (at >= last)
        return curve_.back();
    const auto i = static_cast<std::size_t>(at);
    const double part = at - static_cast<double>(i);
    return static_cast<float>((1.0 - part) * static_cast<double>(curve_[i]) +
                              part * static_cast<double>(curve_[i + 1]));
}

void WaveShaperNode::twice(State& state, std::span<const float, kQuantum> in,
                           std::span<float, kQuantum> out) const {
    // Up: the frames given, late by half the filter, and between them those the filter works out
    std::copy(state.up.begin() + kFrames, state.up.end(), state.up.begin());
    std::copy(in.begin(), in.end(), state.up.end() - kFrames);
    std::copy(state.down.begin() + 2 * kFrames, state.down.end(), state.down.begin());
    float* wide = state.down.data() + 2 * kDownTaps;
    const float* now = state.up.data() + kUpTaps;
    for (std::size_t i = 0; i < kFrames; i++) {
        float between = 0.0f;
        for (std::size_t k = 0; k < kUpTaps; k++)
            between += upKernel_[k] * *(now + i - k);
        wide[2 * i] = shaped(*(now + i - kUpTaps / 2));
        wide[2 * i + 1] = shaped(between);
    }
    // And down again
    for (std::size_t i = 0; i < kFrames; i++) {
        float sum = 0.5f * *(wide + 2 * i - kDownTaps);
        const float* odd = wide + 2 * i - 1;
        for (std::size_t k = 0; k < kDownTaps; k++)
            sum += downKernel_[k] * *(odd - 2 * k);
        out[i] = sum;
    }
}

void WaveShaperNode::process() {
    out_.channels = in_.channels;
    out_.silent = false;
    for (std::size_t c = 0; c < static_cast<std::size_t>(in_.channels); c++) {
        if (oversample_ == Oversample::Twice)
            twice(state_[c], in_.data[c], out_.data[c]);
        else
            for (std::size_t i = 0; i < kFrames; i++)
                out_.data[c][i] = shaped(in_.data[c][i]);
    }
}

// Panner

void PanNode::process() {
    if (pan_ == 0.0f) {
        out_ = in_;
        return;
    }
    const double pan = std::clamp(static_cast<double>(pan_), -1.0, 1.0);
    const auto turn = [](double x) {
        return std::array{static_cast<float>(std::cos(x * kPi / 2.0)),
                          static_cast<float>(std::sin(x * kPi / 2.0))};
    };
    const bool mono = in_.channels == 1;
    const auto& left = in_.data[0];
    const auto& right = in_.data[1];
    out_.channels = 2;
    out_.silent = in_.silent;
    const auto [toLeft, toRight] = turn(mono ? pan * 0.5 + 0.5 : pan <= 0.0 ? pan + 1.0 : pan);
    for (std::size_t i = 0; i < kFrames; i++) {
        if (mono) {
            out_.data[0][i] = left[i] * toLeft;
            out_.data[1][i] = left[i] * toRight;
        } else if (pan <= 0.0) {
            // Leaning left: the right one moves over
            out_.data[0][i] = left[i] + right[i] * toLeft;
            out_.data[1][i] = right[i] * toRight;
        } else {
            out_.data[0][i] = left[i] * toLeft;
            out_.data[1][i] = right[i] + left[i] * toRight;
        }
    }
}

// Convolver

/// An impulse cut into blocks of one size, each a spectrum: a block of sound in, the same block of its echo
/// out
class ConvolverNode::Blocks {
public:
    using Number = Fourier::Number;

    Blocks(std::size_t block, std::span<const float> left, std::span<const float> right)
        : block_(block), fourier_(2 * block), work_(2 * block), before_(block),
          count_((left.size() + block - 1) / block) {
        for (auto& side : sounds_)
            side.assign(count_ * (block + 1), {});
        for (std::size_t s = 0; s < 2; s++) {
            const std::span<const float> impulse = s == 0 ? left : right;
            impulses_[s].resize(count_ * (block + 1));
            for (std::size_t b = 0; b < count_; b++) {
                std::ranges::fill(work_, Number{});
                for (std::size_t i = 0; i < block && b * block + i < impulse.size(); i++)
                    // Divided by the size here, as the transform back isn't
                    work_[i] = impulse[b * block + i] / static_cast<float>(2 * block);
                fourier_.run(work_);
                std::copy_n(work_.begin(), block + 1,
                            impulses_[s].begin() + static_cast<std::ptrdiff_t>(b * (block + 1)));
            }
        }
    }

    void run(const float* left, const float* right, float* outLeft, float* outRight) noexcept {
        // Both sides in one transform: left as the real part, right as the imaginary one
        for (std::size_t i = 0; i < block_; i++) {
            work_[i] = before_[i];
            before_[i] = {left[i], right[i]};
            work_[block_ + i] = before_[i];
        }
        fourier_.run(work_);
        const std::size_t size = 2 * block_;
        const std::size_t bins = block_ + 1;
        newest_ = newest_ == 0 ? count_ - 1 : newest_ - 1;
        for (std::size_t k = 0; k < bins; k++) {
            const Number a = work_[k];
            const Number b = std::conj(work_[(size - k) % size]);
            const Number difference = a - b;
            sounds_[0][newest_ * bins + k] = 0.5f * (a + b);
            sounds_[1][newest_ * bins + k] = {0.5f * difference.imag(), -0.5f * difference.real()};
        }
        std::ranges::fill(work_, Number{});
        for (std::size_t b = 0; b < count_; b++) {
            const std::size_t from = ((newest_ + b) % count_) * bins;
            const Number* l = &sounds_[0][from];
            const Number* r = &sounds_[1][from];
            const Number* hl = &impulses_[0][b * bins];
            const Number* hr = &impulses_[1][b * bins];
            for (std::size_t k = 0; k < bins; k++) {
                const Number x = Fourier::times(l[k], hl[k]);
                const Number y = Fourier::times(r[k], hr[k]);
                // x + iy, and conj(x) + i conj(y) at the mirrored frequency
                work_[k] += Number{x.real() - y.imag(), x.imag() + y.real()};
                if (k > 0 && k < block_)
                    work_[size - k] += Number{x.real() + y.imag(), y.real() - x.imag()};
            }
        }
        // Back: the transform of the conjugate, conjugated
        for (Number& n : work_)
            n = std::conj(n);
        fourier_.run(work_);
        for (std::size_t i = 0; i < block_; i++) {
            outLeft[i] = work_[block_ + i].real();
            outRight[i] = -work_[block_ + i].imag();
        }
    }

private:
    std::size_t block_;
    Fourier fourier_;
    std::vector<Number> work_;
    std::vector<Number> before_;
    std::size_t count_;
    std::size_t newest_ = 0;
    std::array<std::vector<Number>, 2> impulses_;
    /// The last blocks of sound, as spectra, from `newest_` on
    std::array<std::vector<Number>, 2> sounds_;
};

ConvolverNode::ConvolverNode(SoundGraph& graph, const std::array<std::vector<float>, 2>& impulse)
    : SoundNode(graph) {
    const std::span<const float> left = impulse[0];
    const std::span<const float> right = impulse[1];
    const std::size_t head = std::min(kTail, left.size());
    head_ = std::make_unique<Blocks>(kFrames, left.first(head), right.first(head));
    if (left.size() > kTail)
        rest_ = std::make_unique<Blocks>(kTail, left.subspan(kTail), right.subspan(kTail));
    for (std::size_t s = 0; s < 2; s++) {
        gathered_[s].assign(kTail, 0.0f);
        ready_[s].assign(kTail, 0.0f);
    }
    // Till all that it keeps is silent too
    tail_ = static_cast<double>(left.size() + 2 * kTail) / graph.sampleRate();
}

ConvolverNode::~ConvolverNode() = default;

void ConvolverNode::process() {
    const auto& left = in_.data[0];
    const auto& right = in_.data[in_.channels == 1 ? 0 : 1];
    out_.channels = 2;
    out_.silent = false;
    head_->run(left.data(), right.data(), out_.data[0].data(), out_.data[1].data());
    if (!rest_)
        return;
    // The rest of the impulse starts a whole block later: that block's sound is worked out once it is full
    for (std::size_t i = 0; i < kFrames; i++) {
        out_.data[0][i] += ready_[0][at_ + i];
        out_.data[1][i] += ready_[1][at_ + i];
        gathered_[0][at_ + i] = left[i];
        gathered_[1][at_ + i] = right[i];
    }
    at_ += kFrames;
    if (at_ == kTail) {
        at_ = 0;
        rest_->run(gathered_[0].data(), gathered_[1].data(), ready_[0].data(), ready_[1].data());
    }
}

} // namespace lcd
