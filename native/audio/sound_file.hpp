#pragma once

// Sound files as the web version's decodeAudioData reads them: Ogg Vorbis and WAV, at the sound graph's rate

#include "audio/sound_buffer.hpp"

#include <cstddef>
#include <span>

namespace lcd {

/// Decodes a whole Ogg Vorbis or WAV file, converted to `sampleRate` if it has another. Mono and stereo only.
/// @throws std::runtime_error naming what is wrong with it
SoundBuffer decodeSound(std::span<const std::byte> file, double sampleRate = kSampleRate);

/// Whether this build reads Ogg Vorbis (it needs libvorbisfile when built)
bool readsVorbis();

} // namespace lcd
