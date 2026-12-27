#include "audio/sound_file.hpp"

#include <SDL3/SDL_audio.h>
#include <SDL3/SDL_error.h>
#include <SDL3/SDL_iostream.h>
#include <SDL3/SDL_stdinc.h>

#if LCD_HAVE_VORBIS
// Without the callbacks it would define in every file that includes it
#define OV_EXCLUDE_STATIC_CALLBACKS
#include <vorbis/vorbisfile.h>
#endif

#if LCD_HAVE_OPUS
#include <opusfile.h>
#endif

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace lcd {

namespace {

/// The longest sound decoded, so that a broken length can't ask for all memory (10 minutes of stereo at 48 kHz)
constexpr std::size_t kMostSamples = std::size_t{10} * 60 * 48'000 * 2;

[[noreturn]] void fail(const std::string& why) {
    throw std::runtime_error("Unreadable sound: " + why);
}

bool startsWith(std::span<const std::byte> file, const char* magic) {
    const std::size_t length = std::strlen(magic);
    return file.size() >= length && std::memcmp(file.data(), magic, length) == 0;
}

/// Interleaved float samples at `rate`, split into channels at `sampleRate`
SoundBuffer fromInterleaved(const float* samples, std::size_t count, int channels, int rate, double sampleRate) {
    if (channels < 1 || channels > 2)
        fail(std::to_string(channels) + " channels, where mono or stereo is wanted");
    if (rate <= 0)
        fail("no sample rate");
    const float* data = samples;
    std::size_t total = count;
    // SDL frees what it converts
    std::unique_ptr<Uint8, decltype(&SDL_free)> converted(nullptr, SDL_free);
    const auto target = static_cast<int>(std::lround(sampleRate));
    if (rate != target && count > 0) {
        const SDL_AudioSpec from{SDL_AUDIO_F32, channels, rate};
        const SDL_AudioSpec to{SDL_AUDIO_F32, channels, target};
        Uint8* out = nullptr;
        int bytes = 0;
        if (!SDL_ConvertAudioSamples(&from, reinterpret_cast<const Uint8*>(samples),
                                     static_cast<int>(count * sizeof(float)), &to, &out, &bytes))
            fail(std::string("converting its rate: ") + SDL_GetError());
        converted.reset(out);
        data = reinterpret_cast<const float*>(out);
        total = static_cast<std::size_t>(bytes) / sizeof(float);
    }
    SoundBuffer buffer;
    buffer.sampleRate = sampleRate;
    const auto c = static_cast<std::size_t>(channels);
    const std::size_t frames = total / c;
    buffer.channels.assign(c, std::vector<float>(frames));
    for (std::size_t i = 0; i < frames; i++)
        for (std::size_t k = 0; k < c; k++)
            buffer.channels[k][i] = data[i * c + k];
    return buffer;
}

#if LCD_HAVE_VORBIS
/// The file in memory as libvorbisfile reads it
struct MemoryFile {
    std::span<const std::byte> bytes;
    std::size_t at = 0;

    static std::size_t read(void* into, std::size_t size, std::size_t count, void* self) {
        auto& file = *static_cast<MemoryFile*>(self);
        if (size == 0)
            return 0;
        const std::size_t items = std::min(count, (file.bytes.size() - file.at) / size);
        std::memcpy(into, file.bytes.data() + file.at, items * size);
        file.at += items * size;
        return items;
    }
    static int seek(void* self, ogg_int64_t offset, int whence) {
        auto& file = *static_cast<MemoryFile*>(self);
        const auto size = static_cast<ogg_int64_t>(file.bytes.size());
        ogg_int64_t to = offset;
        if (whence == SEEK_CUR)
            to += static_cast<ogg_int64_t>(file.at);
        else if (whence == SEEK_END)
            to += size;
        else if (whence != SEEK_SET)
            return -1;
        if (to < 0 || to > size)
            return -1;
        file.at = static_cast<std::size_t>(to);
        return 0;
    }
    static long tell(void* self) { return static_cast<long>(static_cast<MemoryFile*>(self)->at); }
};

SoundBuffer decodeVorbis(std::span<const std::byte> file, double sampleRate) {
    MemoryFile source{file};
    const ov_callbacks callbacks{MemoryFile::read, MemoryFile::seek, nullptr, MemoryFile::tell};
    OggVorbis_File vorbis{};
    if (const int error = ov_open_callbacks(&source, &vorbis, nullptr, 0, callbacks); error < 0)
        fail("not Ogg Vorbis, or damaged (libvorbisfile error " + std::to_string(error) + ")");
    const std::unique_ptr<OggVorbis_File, decltype(&ov_clear)> owned(&vorbis, ov_clear);
    const vorbis_info* info = ov_info(&vorbis, -1);
    if (!info)
        fail("no stream in it");
    const int channels = info->channels;
    const long rate = info->rate;
    if (channels < 1 || channels > 2)
        fail(std::to_string(channels) + " channels, where mono or stereo is wanted");
    std::vector<float> samples;
    int link = 0;
    for (int holes = 0;;) {
        float** pcm = nullptr;
        const long frames = ov_read_float(&vorbis, &pcm, 4096, &link);
        if (frames == 0)
            break;
        if (frames == OV_HOLE) {
            // A gap in the data, decoding goes on after it: unless the whole file is gaps
            if (++holes > 1000)
                fail("damaged throughout");
            continue;
        }
        if (frames < 0)
            fail("damaged (libvorbisfile error " + std::to_string(frames) + ")");
        // A file of several streams one after the other has to keep to the first one's format
        const vorbis_info* now = ov_info(&vorbis, link);
        if (!now || now->channels != channels || now->rate != rate)
            fail("streams of different formats one after the other");
        for (long i = 0; i < frames; i++)
            for (int c = 0; c < channels; c++)
                samples.push_back(pcm[c][i]);
        if (samples.size() > kMostSamples)
            fail("longer than 10 minutes");
    }
    if (samples.empty())
        fail("no sound in it");
    return fromInterleaved(samples.data(), samples.size(), channels, static_cast<int>(rate), sampleRate);
}
#endif

#if LCD_HAVE_OPUS
SoundBuffer decodeOpus(std::span<const std::byte> file, double sampleRate) {
    int error = 0;
    const std::unique_ptr<OggOpusFile, decltype(&op_free)> opus(
        op_open_memory(reinterpret_cast<const unsigned char*>(file.data()), file.size(), &error), op_free);
    if (!opus)
        fail("not Ogg Opus, or damaged (libopusfile error " + std::to_string(error) + ")");
    const int channels = op_channel_count(opus.get(), -1);
    if (channels < 1 || channels > 2)
        fail(std::to_string(channels) + " channels, where mono or stereo is wanted");
    std::vector<float> samples;
    // 120 ms, the longest packet
    std::vector<float> packet(static_cast<std::size_t>(5760) * 2);
    for (int holes = 0;;) {
        int link = 0;
        const int frames = op_read_float(opus.get(), packet.data(), static_cast<int>(packet.size()), &link);
        if (frames == 0)
            break;
        if (frames == OP_HOLE) {
            if (++holes > 1000)
                fail("damaged throughout");
            continue;
        }
        if (frames < 0)
            fail("damaged (libopusfile error " + std::to_string(frames) + ")");
        if (op_channel_count(opus.get(), link) != channels)
            fail("streams of different formats one after the other");
        samples.insert(samples.end(), packet.begin(),
                       packet.begin() + static_cast<std::ptrdiff_t>(frames) * channels);
        if (samples.size() > kMostSamples)
            fail("longer than 10 minutes");
    }
    if (samples.empty())
        fail("no sound in it");
    // Opus always plays at 48 kHz
    return fromInterleaved(samples.data(), samples.size(), channels, 48'000, sampleRate);
}
#endif

/// An Ogg file whose first packet is Opus's: it comes after the page's 28 bytes
bool isOpus(std::span<const std::byte> file) {
    return file.size() >= 36 && startsWith(file.subspan(28), "OpusHead");
}

SoundBuffer decodeWav(std::span<const std::byte> file, double sampleRate) {
    SDL_IOStream* stream = SDL_IOFromConstMem(file.data(), file.size());
    if (!stream)
        fail(SDL_GetError());
    SDL_AudioSpec spec{};
    Uint8* raw = nullptr;
    Uint32 length = 0;
    if (!SDL_LoadWAV_IO(stream, true, &spec, &raw, &length))
        fail(std::string("a damaged WAV: ") + SDL_GetError());
    const std::unique_ptr<Uint8, decltype(&SDL_free)> owned(raw, SDL_free);
    if (spec.channels < 1 || spec.channels > 2)
        fail(std::to_string(spec.channels) + " channels, where mono or stereo is wanted");
    // To float at its own rate first, then on as Ogg is
    const SDL_AudioSpec asFloat{SDL_AUDIO_F32, spec.channels, spec.freq};
    Uint8* out = nullptr;
    int bytes = 0;
    if (!SDL_ConvertAudioSamples(&spec, raw, static_cast<int>(length), &asFloat, &out, &bytes))
        fail(std::string("converting its samples: ") + SDL_GetError());
    const std::unique_ptr<Uint8, decltype(&SDL_free)> floats(out, SDL_free);
    const std::size_t count = static_cast<std::size_t>(bytes) / sizeof(float);
    if (count == 0)
        fail("no sound in it");
    if (count > kMostSamples)
        fail("longer than 10 minutes");
    return fromInterleaved(reinterpret_cast<const float*>(out), count, spec.channels, spec.freq, sampleRate);
}

} // namespace

SoundBuffer decodeSound(std::span<const std::byte> file, double sampleRate) {
    if (startsWith(file, "OggS") && isOpus(file)) {
#if LCD_HAVE_OPUS
        return decodeOpus(file, sampleRate);
#else
        fail("built without libopusfile, Ogg Opus can't be read");
#endif
    }
    if (startsWith(file, "OggS")) {
#if LCD_HAVE_VORBIS
        return decodeVorbis(file, sampleRate);
#else
        fail("built without libvorbis, Ogg Vorbis can't be read");
#endif
    }
    if (startsWith(file, "RIFF"))
        return decodeWav(file, sampleRate);
    fail("neither Ogg Vorbis, Ogg Opus nor WAV");
}

bool readsVorbis() {
    return LCD_HAVE_VORBIS != 0;
}

bool readsOpus() {
    return LCD_HAVE_OPUS != 0;
}

} // namespace lcd
