#pragma once

// Chromium's dynamics compressor (third_party/blink/renderer/platform/audio/dynamics_compressor.cc), the one the
// web version's DynamicsCompressorNode runs in Chrome, ported to plain C++. Its notice is in compressor.cpp.

#include <array>
#include <span>

namespace lcd {

class Compressor {
public:
    struct Settings {
        float threshold = -24.0f;
        float knee = 30.0f;
        float ratio = 12.0f;
        float attack = 0.003f;
        float release = 0.25f;
    };

    Compressor(float sampleRate, Settings settings);

    /// Compresses two channels in place, linked (a mono sound comes as the same channel twice)
    void process(std::span<float> left, std::span<float> right) noexcept;
    void reset() noexcept;
    /// Seconds it delays its input (LatencyTime)
    double latency() const { return lastPreDelayFrames_ / static_cast<double>(sampleRate_); }
    /// Seconds it keeps working once its input stops (TailTime): its meter's release, 5 times
    static constexpr double kTail = 5 * 0.325;
    /// dB taken off, for a meter
    float reduction() const { return meteringGain_; }

private:
    static constexpr int kMostPreDelayFrames = 1024;
    static constexpr int kPreDelayMask = kMostPreDelayFrames - 1;

    float kneeCurve(float x, float k) const;
    float saturate(float x, float k) const;
    float kAtSlope(float desiredSlope) const;
    float updateStaticCurve(float dbThreshold, float dbKnee, float ratio);
    void setPreDelay(float seconds);

    Settings settings_;
    float sampleRate_;
    float detectorAverage_ = 0.0f;
    float compressorGain_ = 1.0f;
    float meteringReleaseK_ = 0.0f;
    float meteringGain_ = 1.0f;

    unsigned lastPreDelayFrames_ = 256;
    std::array<std::array<float, kMostPreDelayFrames>, 2> preDelay_{};
    int preDelayRead_ = 0;
    int preDelayWrite_ = 256;

    float dbMaxAttackCompressionDiff_ = -1.0f;
    float ratio_ = -1.0f;
    float slope_ = -1.0f;
    float linearThreshold_ = -1.0f;
    float dbThreshold_ = -1.0f;
    float dbKnee_ = -1.0f;
    float kneeThreshold_ = -1.0f;
    float dbKneeThreshold_ = -1.0f;
    float dbYKneeThreshold_ = -1.0f;
    float knee_ = -1.0f;
};

} // namespace lcd
