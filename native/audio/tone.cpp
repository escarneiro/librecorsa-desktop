#include "audio/tone.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace lcd {

void Tone::render(std::span<float> stereo) noexcept {
    constexpr double step = 2.0 * std::numbers::pi * kHertz / kSampleRate;
    constexpr auto fadeStep = static_cast<float>(kLoudness / (kFadeSeconds * kSampleRate));
    const float target = playing_.load(std::memory_order_relaxed) ? kLoudness : 0.0F;
    for (std::size_t i = 0; i + 1 < stereo.size(); i += 2) {
        loudness_ += std::clamp(target - loudness_, -fadeStep, fadeStep);
        stereo[i] = stereo[i + 1] = loudness_ * static_cast<float>(std::sin(phase_));
        phase_ = std::fmod(phase_ + step, 2.0 * std::numbers::pi);
    }
}

} // namespace lcd
