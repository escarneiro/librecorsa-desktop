#include "audio/output.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <stdexcept>
#include <string>

namespace lcd {

AudioOutput::AudioOutput(AudioSource& source) : source_(source) {
    // About 11 ms: short enough for an engine to follow the pedal
    SDL_SetHint(SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES, "512");
    // What the system's volume mixer shows
    SDL_SetHint(SDL_HINT_APP_NAME, "librecorsa-desktop");
    SDL_SetHint(SDL_HINT_AUDIO_DEVICE_STREAM_ROLE, "Game");
    // Ctrl+C stays ours
    SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, "1");
    if (!SDL_InitSubSystem(SDL_INIT_AUDIO))
        throw std::runtime_error(std::string("No sound: ") + SDL_GetError());
    const SDL_AudioSpec spec{SDL_AUDIO_F32, kChannels, kSampleRate};
    stream_ =
        SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, &AudioOutput::onWanted, this);
    if (stream_ == nullptr) {
        const std::string why = SDL_GetError();
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
        throw std::runtime_error("No sound: " + why);
    }
    // It is opened paused
    SDL_ResumeAudioStreamDevice(stream_);
}

AudioOutput::~AudioOutput() {
    // Closes the device too
    SDL_DestroyAudioStream(stream_);
    SDL_QuitSubSystem(SDL_INIT_AUDIO);
}

void AudioOutput::setPaused(bool paused) {
    if (paused)
        SDL_PauseAudioStreamDevice(stream_);
    else
        SDL_ResumeAudioStreamDevice(stream_);
}

void AudioOutput::onWanted(void* self, SDL_AudioStream* stream, int additionalBytes, int /*totalBytes*/) {
    // Not through stream_: the first call may come before the constructor has set it
    static_cast<AudioOutput*>(self)->give(stream, additionalBytes);
}

void AudioOutput::give(SDL_AudioStream* stream, int bytes) noexcept {
    constexpr int frameBytes = kChannels * static_cast<int>(sizeof(float));
    int frames = (bytes + frameBytes - 1) / frameBytes;
    if (frames <= 0)
        return;
    counter_.asked(static_cast<double>(frames) / kSampleRate);
    while (frames > 0) {
        const int now = std::min(frames, static_cast<int>(portion_.size()) / kChannels);
        const std::span<float> part(portion_.data(), static_cast<std::size_t>(now * kChannels));
        source_.render(part);
        SDL_PutAudioStreamData(stream, part.data(), static_cast<int>(part.size_bytes()));
        frames -= now;
    }
}

} // namespace lcd
