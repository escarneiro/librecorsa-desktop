#pragma once

#include "audio/sound_buffer.hpp"
#include "core/jsmath.hpp"

#include <SDL3/SDL_hints.h>

#include <filesystem>
#include <nlohmann/json.hpp>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <numbers>
#include <vector>

namespace lcd::test {

/// A made-up bank's file: a tone and xorshift noise, the same in each channel (the tool's `madeUpSound`)
inline std::shared_ptr<const SoundBuffer> madeUpSound(const nlohmann::json& file, double sampleRate) {
    auto buffer = std::make_shared<SoundBuffer>();
    buffer->sampleRate = sampleRate;
    const std::size_t frames = file.at("frames");
    const double tone = file.at("tone");
    std::vector<float> samples(frames);
    auto s = file.at("seed").get<std::uint32_t>();
    for (std::size_t n = 0; n < frames; n++) {
        s ^= s << 13;
        s ^= s >> 17;
        s ^= s << 5;
        const double noise = static_cast<double>(s) / 4294967296.0 * 2.0 - 1.0;
        samples[n] = static_cast<float>(
            0.5 * js::sin(2.0 * std::numbers::pi * tone * static_cast<double>(n) / sampleRate) +
            0.25 * noise);
    }
    buffer->channels.assign(file.at("channels").get<std::size_t>(), samples);
    return buffer;
}

/// What is played goes to a file meanwhile, never to a device of this computer. To be there before anything
/// of SDL's sound begins: what has begun keeps its device
struct HeardInFile {
    explicit HeardInFile(const std::filesystem::path& file) {
        SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "disk");
        SDL_SetHint(SDL_HINT_AUDIO_DISK_OUTPUT_FILE, file.string().c_str());
    }
    ~HeardInFile() {
        SDL_ResetHint(SDL_HINT_AUDIO_DRIVER);
        SDL_ResetHint(SDL_HINT_AUDIO_DISK_OUTPUT_FILE);
    }
    HeardInFile(const HeardInFile&) = delete;
    HeardInFile& operator=(const HeardInFile&) = delete;
};

} // namespace lcd::test
