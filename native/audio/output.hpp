#pragma once

#include "audio/gap_counter.hpp"

#include <array>
#include <span>

struct SDL_AudioStream;

namespace lcd {

constexpr int kSampleRate = 48'000;

/// Something that makes sound
class AudioSource {
public:
    virtual ~AudioSource() = default;
    /// Fills in the next samples: left, right, left, right, each -1 to 1. Called on the sound thread, which
    /// can't wait: no locks, no memory allocation, no files.
    virtual void render(std::span<float> stereo) noexcept = 0;
};

/// Plays a source on the system's default device, and follows when the user picks another
class AudioOutput {
public:
    /// Starts at once.
    /// @param source has to outlive this
    /// @throws std::runtime_error when there is nothing to play on
    explicit AudioOutput(AudioSource& source);
    /// When it returns, the source is not called again
    ~AudioOutput();
    AudioOutput(const AudioOutput&) = delete;
    AudioOutput& operator=(const AudioOutput&) = delete;

    /// Lets the device rest, and wakes it: the source is not called meanwhile
    void setPaused(bool paused);

    /// Times the sound probably broke off, as far as can be told from here
    int gaps() const { return counter_.gaps(); }

private:
    static constexpr int kChannels = 2;

    static void onWanted(void* self, SDL_AudioStream* stream, int additionalBytes, int totalBytes);
    void give(SDL_AudioStream* stream, int bytes) noexcept;

    AudioSource& source_;
    GapCounter counter_;
    std::array<float, 1024 * kChannels> portion_{};
    SDL_AudioStream* stream_ = nullptr;
};

} // namespace lcd
