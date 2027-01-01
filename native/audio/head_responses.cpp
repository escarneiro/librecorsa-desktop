#include "audio/head_responses.hpp"

#include "core/jsmath.hpp"
#include "embedded/kHeadResponses.hpp"

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdint>
#include <numbers>

// Ported from Chromium 157.0.8103.38's hrtf_database.cc, hrtf_elevation.cc, hrtf_kernel.cc, fft_frame.cc
// (Copyright (C) 2010 Google Inc.) and media/base/sinc_resampler.cc (Copyright 2012 The Chromium Authors),
// all BSD-style: the notices are in LICENSE.chromium. The names in comments are Chromium's. The transform
// itself is this file's own.

namespace lcd {

namespace {

constexpr double kPi = std::numbers::pi;
using Complex = std::complex<double>;

/// The transform of `N` real numbers through one of half as many complex ones
template <std::size_t N> class RealTransform {
public:
    static constexpr std::size_t kHalf = N / 2;

    RealTransform() {
        for (std::size_t k = 0; k < kHalf; k++) {
            const double angle = -2.0 * kPi * static_cast<double>(k) / static_cast<double>(N);
            turn_[k] = {std::cos(angle), std::sin(angle)};
        }
        std::size_t reversed = 0;
        for (std::size_t k = 0; k < kHalf; k++) {
            order_[k] = reversed;
            std::size_t bit = kHalf >> 1;
            for (; bit != 0 && (reversed & bit) != 0; bit >>= 1)
                reversed ^= bit;
            reversed |= bit;
        }
    }

    void forward(const float* in, float* real, float* imaginary) const {
        std::array<Complex, kHalf> z;
        for (std::size_t k = 0; k < kHalf; k++)
            z[order_[k]] = {static_cast<double>(in[2 * k]), static_cast<double>(in[2 * k + 1])};
        run<false>(z);
        real[0] = static_cast<float>(z[0].real() + z[0].imag());
        imaginary[0] = static_cast<float>(z[0].real() - z[0].imag());
        for (std::size_t k = 1; k < kHalf; k++) {
            const Complex a = z[k];
            const Complex b = std::conj(z[kHalf - k]);
            const Complex even = 0.5 * (a + b);
            const Complex half = 0.5 * (a - b);
            const Complex odd = times({half.imag(), -half.real()}, turn_[k]);
            real[k] = static_cast<float>(even.real() + odd.real());
            imaginary[k] = static_cast<float>(even.imag() + odd.imag());
        }
    }

    void back(const float* real, const float* imaginary, float* out) const {
        std::array<Complex, kHalf> z;
        z[0] = {0.5 * (static_cast<double>(real[0]) + static_cast<double>(imaginary[0])),
                0.5 * (static_cast<double>(real[0]) - static_cast<double>(imaginary[0]))};
        for (std::size_t k = 1; k < kHalf; k++) {
            const Complex a{static_cast<double>(real[k]), static_cast<double>(imaginary[k])};
            const Complex b{static_cast<double>(real[kHalf - k]), -static_cast<double>(imaginary[kHalf - k])};
            const Complex odd = times(0.5 * (a - b), std::conj(turn_[k]));
            z[order_[k]] = 0.5 * (a + b) + Complex{-odd.imag(), odd.real()};
        }
        run<true>(z);
        constexpr double kScale = 1.0 / static_cast<double>(kHalf);
        for (std::size_t k = 0; k < kHalf; k++) {
            out[2 * k] = static_cast<float>(z[k].real() * kScale);
            out[2 * k + 1] = static_cast<float>(z[k].imag() * kScale);
        }
    }

private:
    /// Without the standard's care for infinities, which costs a call each
    static Complex times(Complex a, Complex b) {
        return {a.real() * b.real() - a.imag() * b.imag(), a.real() * b.imag() + a.imag() * b.real()};
    }

    template <bool Back> void run(std::array<Complex, kHalf>& z) const {
        for (std::size_t half = 1; half < kHalf; half *= 2) {
            const std::size_t step = N / (2 * half);
            for (std::size_t from = 0; from < kHalf; from += 2 * half)
                for (std::size_t k = 0; k < half; k++) {
                    const Complex w = Back ? std::conj(turn_[k * step]) : turn_[k * step];
                    const Complex b = times(z[from + k + half], w);
                    const Complex a = z[from + k];
                    z[from + k] = a + b;
                    z[from + k + half] = a - b;
                }
        }
    }

    std::array<Complex, kHalf> turn_;
    std::array<std::size_t, kHalf> order_;
};

template <std::size_t N> const RealTransform<N>& transform() {
    static const RealTransform<N> made;
    return made;
}

/// The frames of one measured response, and how they were measured
constexpr std::size_t kResponseFrames = 256;
constexpr double kResponseRate = 44'100.0;
constexpr unsigned kAzimuthSpacing = 15;
constexpr unsigned kMeasuredAzimuths = 360 / kAzimuthSpacing;
/// Azimuths between two measured ones (kInterpolationFactor)
constexpr unsigned kBetween = HeadResponses::kAzimuths / kMeasuredAzimuths;

/// How high was measured at each azimuth (kMaxElevations)
constexpr std::array<int, kMeasuredAzimuths> kHighest{90, 45, 60, 45, 75, 45, 60, 45, 75, 45, 60, 45,
                                                      75, 45, 60, 45, 75, 45, 60, 45, 75, 45, 60, 45};
/// The elevations in the file's order (kElevationIndexTable)
constexpr std::array<int, HeadResponses::kElevations> kFileOrder{0, 15, 30, 45, 60, 75, 90, 315, 330, 345};

static_assert(sizeof(kHeadResponses) ==
              kMeasuredAzimuths * HeadResponses::kElevations * kResponseFrames * 2 * sizeof(std::int16_t));

/// One ear's measured response
std::array<float, kResponseFrames> measured(unsigned ear, unsigned azimuth, int elevation) {
    const int positive = elevation < 0 ? elevation + 360 : elevation;
    const auto found = std::find(kFileOrder.begin(), kFileOrder.end(), positive);
    const std::size_t index =
        azimuth * HeadResponses::kElevations + static_cast<std::size_t>(found - kFileOrder.begin());
    std::array<float, kResponseFrames> out{};
    for (std::size_t i = 0; i < kResponseFrames; i++) {
        const std::size_t at = ((index * kResponseFrames + i) * 2 + ear) * 2;
        const auto bits = static_cast<std::uint16_t>(kHeadResponses[at] | (kHeadResponses[at + 1] << 8));
        out[i] = static_cast<float>(static_cast<std::int16_t>(bits)) /
                 (static_cast<std::int16_t>(bits) < 0 ? 32768.0f : 32767.0f);
    }
    return out;
}

/// SincResampler with its kernel of 32 frames, from the responses' rate to ours. As many frames as a fold
/// takes
std::array<float, kFold / 2> resampled(const std::array<float, kResponseFrames>& in) {
    constexpr int kKernel = 32;
    constexpr int kOffsets = 32;
    using Kernels = std::array<std::array<float, kKernel>, kOffsets + 1>;
    static const Kernels kKernels = [] {
        Kernels made{};
        // Slower to faster: no cut but the 0.9 against aliasing
        constexpr double kCut = 0.90;
        for (int offset = 0; offset <= kOffsets; offset++) {
            const float part = static_cast<float>(offset) / kOffsets;
            for (int i = 0; i < kKernel; i++) {
                const float at = std::numbers::pi_v<float> * (static_cast<float>(i - kKernel / 2) - part);
                const float x = (static_cast<float>(i) - part) / kKernel;
                const auto window =
                    static_cast<float>(0.42 - 0.5 * std::cos(2.0 * kPi * static_cast<double>(x)) +
                                       0.08 * std::cos(4.0 * kPi * static_cast<double>(x)));
                const double sinc =
                    at != 0.0f ? std::sin(kCut * static_cast<double>(at)) / static_cast<double>(at) : kCut;
                made[static_cast<std::size_t>(offset)][static_cast<std::size_t>(i)] =
                    static_cast<float>(static_cast<double>(window) * sinc);
            }
        }
        return made;
    }();
    std::array<float, kFold / 2> out{};
    double at = 0.0;
    for (float& v : out) {
        const int whole = static_cast<int>(at);
        const double exact = (at - whole) * kOffsets;
        const int offset = static_cast<int>(exact);
        const double share = exact - offset;
        double sum = 0.0;
        for (int i = 0; i < kKernel; i++) {
            const int from = whole + i - kKernel / 2;
            if (from < 0 || from >= static_cast<int>(kResponseFrames))
                continue;
            const double k1 =
                static_cast<double>(kKernels[static_cast<std::size_t>(offset)][static_cast<std::size_t>(i)]);
            const double k2 = static_cast<double>(
                kKernels[static_cast<std::size_t>(offset) + 1][static_cast<std::size_t>(i)]);
            sum +=
                static_cast<double>(in[static_cast<std::size_t>(from)]) * ((1.0 - share) * k1 + share * k2);
        }
        v = static_cast<float>(sum);
        at += kResponseRate / kHeadSampleRate;
    }
    return out;
}

/// A turn between two frequencies, brought into one half turn either way
double unwrapped(double phase) {
    if (phase < -kPi)
        phase += 2.0 * kPi;
    if (phase > kPi)
        phase -= 2.0 * kPi;
    return phase;
}

/// ExtractAverageGroupDelay: takes most of the wait before the loudest part out of the response, and gives it
/// (frames)
float takeDelay(std::array<float, kFold / 2>& frames) {
    constexpr std::size_t kSize = kFold / 2;
    std::array<float, kSize / 2> real{};
    std::array<float, kSize / 2> imaginary{};
    transform<kSize>().forward(frames.data(), real.data(), imaginary.data());
    const double sampleDelay = 2.0 * kPi / static_cast<double>(kSize);
    double sum = 0.0;
    double weight = 0.0;
    double last = 0.0;
    for (std::size_t i = 0; i < real.size(); i++) {
        const Complex c{static_cast<double>(real[i]), static_cast<double>(imaginary[i])};
        const double phase = std::arg(c);
        const double magnitude = std::abs(c);
        sum += magnitude * unwrapped(phase - last);
        last = phase;
        weight += magnitude;
    }
    double delay = -(sum / weight) / sampleDelay;
    // 20 frames are left for the response's rise
    if (delay > 20.0)
        delay -= 20.0;
    // AddConstantGroupDelay
    for (std::size_t i = 1; i < real.size(); i++) {
        const Complex c{static_cast<double>(real[i]), static_cast<double>(imaginary[i])};
        const Complex moved =
            std::polar(std::abs(c), std::arg(c) + static_cast<double>(i) * (delay * sampleDelay));
        real[i] = static_cast<float>(moved.real());
        imaginary[i] = static_cast<float>(moved.imag());
    }
    real[0] = 0.0f;
    transform<kSize>().back(real.data(), imaginary.data(), frames.data());
    return static_cast<float>(delay);
}

} // namespace

void toSpectrum(std::span<const float, kFold> frames, Spectrum& out) {
    transform<kFold>().forward(frames.data(), out.real.data(), out.imaginary.data());
}

void fromSpectrum(const Spectrum& in, std::span<float, kFold> frames) {
    transform<kFold>().back(in.real.data(), in.imaginary.data(), frames.data());
}

HeadResponses::Response HeadResponses::between(const Response& a, const Response& b, float x) {
    // CreateInterpolatedKernel, InterpolateFrequencyComponents: loudness blended in decibels, phases by how
    // they turn
    Response out;
    out.delay = std::lerp(a.delay, b.delay, x);
    const double share2 = static_cast<double>(x);
    const double share1 = 1.0 - share2;
    Spectrum mixed;
    const auto plain = [&](float one, float two) {
        return static_cast<float>(share1 * static_cast<double>(one) + share2 * static_cast<double>(two));
    };
    mixed.real[0] = plain(a.spectrum.real[0], b.spectrum.real[0]);
    mixed.imaginary[0] = plain(a.spectrum.imaginary[0], b.spectrum.imaginary[0]);
    double phase = 0.0;
    double last1 = 0.0;
    double last2 = 0.0;
    for (std::size_t i = 1; i < mixed.real.size(); i++) {
        const Complex c1{static_cast<double>(a.spectrum.real[i]),
                         static_cast<double>(a.spectrum.imaginary[i])};
        const Complex c2{static_cast<double>(b.spectrum.real[i]),
                         static_cast<double>(b.spectrum.imaginary[i])};
        const double dB1 = 20.0 * js::log10(std::abs(c1));
        const double dB2 = 20.0 * js::log10(std::abs(c2));
        double s1 = share1;
        double s2 = share2;
        // Keeps the gaps in the high notes
        const double threshold = i > 16 ? 5.0 : 2.0;
        if (dB1 - dB2 < -threshold && dB1 < 0.0) {
            s1 = js::pow(s1, 0.75);
            s2 = 1.0 - s1;
        } else if (dB1 - dB2 > threshold && dB2 < 0.0) {
            s2 = js::pow(s2, 0.75);
            s1 = 1.0 - s2;
        }
        const double magnitude = js::pow(10.0, 0.05 * (s1 * dB1 + s2 * dB2));

        const double phase1 = std::arg(c1);
        const double phase2 = std::arg(c2);
        const double turn1 = unwrapped(phase1 - last1);
        const double turn2 = unwrapped(phase2 - last2);
        last1 = phase1;
        last2 = phase2;
        double turn = s1 * turn1 + s2 * turn2;
        if (turn1 - turn2 > kPi)
            turn = s1 * turn1 + s2 * (2.0 * kPi + turn2);
        else if (turn2 - turn1 > kPi)
            turn = s1 * (2.0 * kPi + turn1) + s2 * turn2;
        phase = unwrapped(phase + turn);
        const Complex c = std::polar(magnitude, phase);
        mixed.real[i] = static_cast<float>(c.real());
        mixed.imaginary[i] = static_cast<float>(c.imag());
    }
    // Its second half silent, or the fold would wrap round
    std::array<float, kFold> frames{};
    fromSpectrum(mixed, frames);
    std::fill(frames.begin() + kFold / 2, frames.end(), 0.0f);
    toSpectrum(frames, out.spectrum);
    return out;
}

HeadResponses::HeadResponses() : all_(static_cast<std::size_t>(2) * kElevations * kAzimuths) {
    for (unsigned ear = 0; ear < 2; ear++)
        for (unsigned level = 0; level < kElevations; level++) {
            const std::size_t first = (static_cast<std::size_t>(ear) * kElevations + level) * kAzimuths;
            const int elevation = -45 + static_cast<int>(level) * 15;
            for (unsigned azimuth = 0; azimuth < kMeasuredAzimuths; azimuth++) {
                Response& made = all_[first + azimuth * kBetween];
                auto frames = resampled(measured(ear, azimuth, std::min(elevation, kHighest[azimuth])));
                made.delay = takeDelay(frames);
                // Faded out where it is cut short
                constexpr std::size_t kFade = 10;
                for (std::size_t i = 0; i < kFade; i++)
                    frames[frames.size() - kFade + i] *= 1.0f - static_cast<float>(i) / kFade;
                std::array<float, kFold> padded{};
                std::copy(frames.begin(), frames.end(), padded.begin());
                toSpectrum(padded, made.spectrum);
            }
            for (unsigned i = 0; i < kAzimuths; i += kBetween)
                for (unsigned k = 1; k < kBetween; k++)
                    all_[first + i + k] = between(all_[first + i], all_[first + (i + kBetween) % kAzimuths],
                                                  static_cast<float>(k) / static_cast<float>(kBetween));
        }
}

HeadResponses::Ears HeadResponses::at(double blend, unsigned azimuth, double elevation) const {
    const auto level = static_cast<unsigned>((std::clamp(elevation, -45.0, 90.0) + 45.0) / 15.0);
    const unsigned next = (azimuth + 1) % kAzimuths;
    const Response& left = response(0, level, azimuth);
    const Response& right = response(1, level, azimuth);
    return {&left.spectrum, &right.spectrum,
            std::lerp(static_cast<double>(left.delay), static_cast<double>(response(0, level, next).delay),
                      blend),
            std::lerp(static_cast<double>(right.delay), static_cast<double>(response(1, level, next).delay),
                      blend)};
}

std::shared_ptr<const HeadResponses> headResponses() {
    static const auto made = std::make_shared<const HeadResponses>();
    return made;
}

} // namespace lcd
