#pragma once

#include "audio/output.hpp"

#include <cstddef>
#include <vector>

namespace lcd {

/// Decoded sound, shared by the nodes that play it (AudioBuffer)
struct SoundBuffer {
    double sampleRate = kSampleRate;
    /// One or two channels of the same length
    std::vector<std::vector<float>> channels;

    std::size_t frames() const { return channels.empty() ? 0 : channels[0].size(); }
    double seconds() const { return static_cast<double>(frames()) / sampleRate; }
};

} // namespace lcd
