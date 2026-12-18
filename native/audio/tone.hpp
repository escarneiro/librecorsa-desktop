#pragma once

#include "audio/output.hpp"

#include <atomic>

namespace lcd {

/// A quiet, steady tone to try the sound with. Fades in and out, as a sudden start or end clicks.
class Tone : public AudioSource {
public:
    static constexpr double kHertz = 440.0;
    static constexpr float kLoudness = 0.05F;
    static constexpr double kFadeSeconds = 0.05;

    /// From any thread
    void setPlaying(bool playing) { playing_.store(playing, std::memory_order_relaxed); }

    void render(std::span<float> stereo) noexcept override;

private:
    std::atomic<bool> playing_ = false;
    // Only on the sound thread
    double phase_ = 0.0;
    float loudness_ = 0.0F;
};

} // namespace lcd
