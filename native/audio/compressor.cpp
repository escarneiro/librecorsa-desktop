/*
 * Ported from Chromium 157.0.8103.38's third_party/blink/renderer/platform/audio/dynamics_compressor.cc:
 * the same steps and the same single-precision arithmetic, on plain arrays in place of Blink's audio buses.
 *
 * Copyright (C) 2011 Google Inc. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 *
 * 1.  Redistributions of source code must retain the above copyright
 *     notice, this list of conditions and the following disclaimer.
 * 2.  Redistributions in binary form must reproduce the above copyright
 *     notice, this list of conditions and the following disclaimer in the
 *     documentation and/or other materials provided with the distribution.
 * 3.  Neither the name of Apple Computer, Inc. ("Apple") nor the names of
 *     its contributors may be used to endorse or promote products derived
 *     from this software without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY APPLE AND ITS CONTRIBUTORS "AS IS" AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
 * WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
 * DISCLAIMED. IN NO EVENT SHALL APPLE OR ITS CONTRIBUTORS BE LIABLE FOR ANY
 * DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
 * (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
 * LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND
 * ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF
 * THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "audio/compressor.hpp"

#include "core/jsmath.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace lcd {

namespace {

// Metering hits peaks instantly, but releases this fast (in seconds).
constexpr float kMeteringReleaseTimeConstant = 0.325f;

constexpr float kPreDelay = 0.006f; // seconds

// Release zone values 0 -> 1.
constexpr float kReleaseZone1 = 0.09f;
constexpr float kReleaseZone2 = 0.16f;
constexpr float kReleaseZone3 = 0.42f;
constexpr float kReleaseZone4 = 0.98f;

constexpr float kABase = 0.9999999999999998f * kReleaseZone1 + 1.8432219684323923e-16f * kReleaseZone2 -
                         1.9373394351676423e-16f * kReleaseZone3 + 8.824516011816245e-18f * kReleaseZone4;
constexpr float kBBase = -1.5788320352845888f * kReleaseZone1 + 2.3305837032074286f * kReleaseZone2 -
                         0.9141194204840429f * kReleaseZone3 + 0.1623677525612032f * kReleaseZone4;
constexpr float kCBase = 0.5334142869106424f * kReleaseZone1 - 1.272736789213631f * kReleaseZone2 +
                         0.9258856042207512f * kReleaseZone3 - 0.18656310191776226f * kReleaseZone4;
constexpr float kDBase = 0.08783463138207234f * kReleaseZone1 - 0.1694162967925622f * kReleaseZone2 +
                         0.08588057951595272f * kReleaseZone3 - 0.00429891410546283f * kReleaseZone4;
constexpr float kEBase = -0.042416883008123074f * kReleaseZone1 + 0.1115693827987602f * kReleaseZone2 -
                         0.09764676325265872f * kReleaseZone3 + 0.028494263462021576f * kReleaseZone4;

// Detector release time.
constexpr float kSatReleaseTime = 0.0025f;

constexpr float kPiOverTwoFloat = static_cast<float>(std::numbers::pi / 2.0);

float ensureFinite(float x, float otherwise) {
    return std::isfinite(x) ? x : otherwise;
}

/// fdlibm::powf: the double pow, rounded (V8's pow is the system's, which gives the same float but in the rarest
/// cases)
float fdlibmPowf(float x, float y) {
    return static_cast<float>(js::pow(x, y));
}

/// audio_utilities::DecibelsToLinear, with the C library's powf
float decibelsToLinear(float decibels) {
    return std::pow(10.0f, 0.05f * decibels);
}

/// audio_utilities::LinearToDecibels, with the C library's log10f
float linearToDecibels(float linear) {
    return 20.0f * std::log10(linear);
}

float flushDenormal(float x) {
    return std::fpclassify(x) == FP_SUBNORMAL ? 0.0f : x;
}

} // namespace

Compressor::Compressor(float sampleRate, Settings settings) : settings_(settings), sampleRate_(sampleRate) {
    reset();
    meteringReleaseK_ = static_cast<float>(1.0 - std::exp(-1.0 / (sampleRate * kMeteringReleaseTimeConstant)));
}

void Compressor::reset() noexcept {
    detectorAverage_ = 0.0f;
    compressorGain_ = 1.0f;
    meteringGain_ = 1.0f;
    for (auto& channel : preDelay_)
        channel.fill(0.0f);
    preDelayRead_ = 0;
    preDelayWrite_ = 256;
    dbMaxAttackCompressionDiff_ = -1.0f;
}

void Compressor::process(std::span<float> left, std::span<float> right) noexcept {
    const std::array<std::span<float>, 2> channels{left, right};
    const auto frames = static_cast<unsigned>(std::min(left.size(), right.size()));

    const float k = updateStaticCurve(settings_.threshold, settings_.knee, settings_.ratio);

    // Makeup gain with empirical/perceptual tuning.
    const float linearPostGain = fdlibmPowf(1.0f / saturate(1.0f, k), 0.6f);

    // Attack parameters.
    const float attackFrames = std::max(0.001f, settings_.attack) * sampleRate_;

    // Release parameters.
    const float releaseFrames = sampleRate_ * settings_.release;

    const float satReleaseFrames = kSatReleaseTime * sampleRate_;

    // A smooth function which passes through four points: y = a + b*x + c*x^2 + d*x^3 + e*x^4, for 4th order
    // polynomial curve fitting where y matches the evenly spaced x values (y1: x == 0 ... y4: x == 3)
    const float a = releaseFrames * kABase;
    const float b = releaseFrames * kBBase;
    const float c = releaseFrames * kCBase;
    const float d = releaseFrames * kDBase;
    const float e = releaseFrames * kEBase;

    setPreDelay(kPreDelay);

    constexpr unsigned kDivisionFrames = 32;

    unsigned frame = 0;
    while (frame < frames) {
        detectorAverage_ = ensureFinite(detectorAverage_, 1.0f);
        const float desiredGain = detectorAverage_;

        // Pre-warp so we get desired_gain after sin() warp below.
        const float scaledDesiredGain = static_cast<float>(js::asin(desiredGain)) / kPiOverTwoFloat;

        // The rate we slew from the current compressor level to the desired level, attacking or releasing
        float envelopeRate = 0.0f;
        const bool isReleasing = scaledDesiredGain > compressorGain_;

        float dbCompressionDiff = 0.0f;
        if (scaledDesiredGain == 0.0f)
            dbCompressionDiff = isReleasing ? -1.0f : 1.0f;
        else
            dbCompressionDiff = linearToDecibels(compressorGain_ / scaledDesiredGain);

        if (isReleasing) {
            // Release mode - dbCompressionDiff should be negative dB
            dbMaxAttackCompressionDiff_ = -1.0f;
            dbCompressionDiff = ensureFinite(dbCompressionDiff, -1.0f);

            // Adaptive release - higher compression (lower dbCompressionDiff) releases faster. Contain within
            // range: -12 -> 0 then scale to go from 0 -> 3
            float x = dbCompressionDiff;
            x = std::clamp(x, -12.0f, 0.0f);
            x = 0.25f * (x + 12.0f);

            const float x2 = x * x;
            const float x3 = x2 * x;
            const float x4 = x2 * x2;
            const float calcReleaseFrames = a + b * x + c * x2 + d * x3 + e * x4;

            constexpr float kDbSpacing = 5.0f;
            const float dbPerFrame = kDbSpacing / calcReleaseFrames;
            envelopeRate = decibelsToLinear(dbPerFrame);
        } else {
            // Attack mode - dbCompressionDiff should be positive dB
            dbCompressionDiff = ensureFinite(dbCompressionDiff, 1.0f);

            // As long as we're still in attack mode, use a rate based off the largest dbCompressionDiff so far
            if (dbMaxAttackCompressionDiff_ == -1.0f || dbMaxAttackCompressionDiff_ < dbCompressionDiff)
                dbMaxAttackCompressionDiff_ = dbCompressionDiff;

            const float dbEffAttenDiff = std::max(0.5f, dbMaxAttackCompressionDiff_);
            const float x = 0.25f / dbEffAttenDiff;
            envelopeRate = 1.0f - fdlibmPowf(x, 1.0f / attackFrames);
        }

        // Inner loop - calculate shaped power average - apply compression.
        int preDelayRead = preDelayRead_;
        int preDelayWrite = preDelayWrite_;
        float detectorAverage = detectorAverage_;
        float compressorGain = compressorGain_;

        const unsigned loopFrames = std::min(kDivisionFrames, frames - frame);
        for (unsigned division = 0; division < loopFrames; ++division) {
            float compressorInput = 0.0f;

            // Predelay signal, computing compression amount from un-delayed version.
            for (std::size_t j = 0; j < 2; ++j) {
                const float undelayed = channels[j][frame];
                preDelay_[j][static_cast<std::size_t>(preDelayWrite)] = undelayed;
                const float absUndelayed = undelayed > 0.0f ? undelayed : -undelayed;
                if (compressorInput < absUndelayed)
                    compressorInput = absUndelayed;
            }

            // Calculate shaped power on undelayed input: linear up to the threshold, then a "knee" portion
            // followed by the "ratio" portion, both transitions smooth (1st derivative matched)
            const float absInput = compressorInput > 0.0f ? compressorInput : -compressorInput;
            const float shapedInput = saturate(absInput, k);

            const float attenuation = absInput <= 0.0001f ? 1.0f : shapedInput / absInput;

            const float dbAttenuation = std::max(2.0f, -linearToDecibels(attenuation));
            const float dbPerFrame = dbAttenuation / satReleaseFrames;
            const float satReleaseRate = decibelsToLinear(dbPerFrame) - 1.0f;

            const bool isRelease = attenuation > detectorAverage;
            const float rate = isRelease ? satReleaseRate : 1.0f;

            detectorAverage += (attenuation - detectorAverage) * rate;
            detectorAverage = std::min(1.0f, detectorAverage);
            detectorAverage = ensureFinite(detectorAverage, 1.0f);

            // Exponential approach to desired gain.
            if (envelopeRate < 1.0f) {
                // Attack - reduce gain to desired.
                compressorGain += (scaledDesiredGain - compressorGain) * envelopeRate;
            } else {
                // Release - exponentially increase gain to 1.0
                compressorGain *= envelopeRate;
                compressorGain = std::min(1.0f, compressorGain);
            }

            // Warp pre-compression gain to smooth out sharp exponential transition points.
            const auto postWarpCompressorGain =
                static_cast<float>(std::sin(static_cast<double>(kPiOverTwoFloat * compressorGain)));

            // Calculate total gain using the linear post-gain.
            const float totalGain = linearPostGain * postWarpCompressorGain;

            // Calculate metering.
            const float dbRealGain = linearToDecibels(postWarpCompressorGain);
            if (dbRealGain < meteringGain_)
                meteringGain_ = dbRealGain;
            else
                meteringGain_ += (dbRealGain - meteringGain_) * meteringReleaseK_;

            // Apply final gain.
            for (std::size_t j = 0; j < 2; ++j)
                channels[j][frame] = preDelay_[j][static_cast<std::size_t>(preDelayRead)] * totalGain;

            frame++;
            preDelayRead = (preDelayRead + 1) & kPreDelayMask;
            preDelayWrite = (preDelayWrite + 1) & kPreDelayMask;
        }

        // Locals back to member variables.
        preDelayRead_ = preDelayRead;
        preDelayWrite_ = preDelayWrite;
        detectorAverage_ = flushDenormal(detectorAverage);
        compressorGain_ = flushDenormal(compressorGain);
    }
}

void Compressor::setPreDelay(float seconds) {
    // Re-configure look-ahead section pre-delay if delay time has changed.
    auto frames = static_cast<unsigned>(seconds * sampleRate_);
    if (frames > kMostPreDelayFrames - 1)
        frames = kMostPreDelayFrames - 1;
    if (lastPreDelayFrames_ != frames) {
        lastPreDelayFrames_ = frames;
        for (auto& channel : preDelay_)
            channel.fill(0.0f);
        preDelayRead_ = 0;
        preDelayWrite_ = static_cast<int>(frames);
    }
}

// Exponential curve for the knee. It is 1st derivative matched at linearThreshold_ and asymptotically approaches the
// value linearThreshold_ + 1 / k.
float Compressor::kneeCurve(float x, float k) const {
    // Linear up to threshold.
    if (x < linearThreshold_)
        return x;
    return linearThreshold_ + (1.0f - static_cast<float>(std::exp(static_cast<double>(-k * (x - linearThreshold_))))) / k;
}

// Full compression curve with constant ratio after knee.
float Compressor::saturate(float x, float k) const {
    if (x < kneeThreshold_)
        return kneeCurve(x, k);
    // Constant ratio after knee.
    const float dbX = linearToDecibels(x);
    const float dbY = dbYKneeThreshold_ + slope_ * (dbX - dbKneeThreshold_);
    return decibelsToLinear(dbY);
}

float Compressor::kAtSlope(float desiredSlope) const {
    const float dbX = dbThreshold_ + dbKnee_;
    const float x = decibelsToLinear(dbX);
    float x2 = 1.0f;
    float dbX2 = 0.0f;
    if (!(x < linearThreshold_)) {
        x2 = static_cast<float>(x * 1.001);
        dbX2 = linearToDecibels(x2);
    }

    // Approximate k given initial values.
    float minK = 0.1f;
    float maxK = 10000.0f;
    float k = 5.0f;
    float slope = 1.0f;
    for (int i = 0; i < 15; ++i) {
        // Approximate 1st derivative with input and output expressed in dB. This slope is equal to the inverse of
        // the compression "ratio".
        if (!(x < linearThreshold_)) {
            const float dbY = linearToDecibels(kneeCurve(x, k));
            const float dbY2 = linearToDecibels(kneeCurve(x2, k));
            slope = (dbY2 - dbY) / (dbX2 - dbX);
        }
        if (slope < desiredSlope)
            maxK = k; // k is too high.
        else
            minK = k; // k is too low.
        // Re-calculate based on geometric mean.
        k = std::sqrt(minK * maxK);
    }
    return k;
}

float Compressor::updateStaticCurve(float dbThreshold, float dbKnee, float ratio) {
    if (dbThreshold != dbThreshold_ || dbKnee != dbKnee_ || ratio != ratio_) {
        // Threshold and knee.
        dbThreshold_ = dbThreshold;
        linearThreshold_ = decibelsToLinear(dbThreshold);
        dbKnee_ = dbKnee;

        // Compute knee parameters.
        ratio_ = ratio;
        slope_ = 1.0f / ratio_;

        const float k = kAtSlope(1.0f / ratio_);

        dbKneeThreshold_ = dbThreshold + dbKnee;
        kneeThreshold_ = decibelsToLinear(dbKneeThreshold_);
        dbYKneeThreshold_ = linearToDecibels(kneeCurve(kneeThreshold_, k));
        knee_ = k;
    }
    return knee_;
}

} // namespace lcd
