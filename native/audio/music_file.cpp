#include "audio/music_file.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <string>
#include <utility>

#if LCD_HAVE_MUSIC
#include <SDL3/SDL_thread.h>
#include <SDL3_sound/SDL_sound.h>
#endif

namespace lcd {

namespace {

/// Kept ahead, in frames: 4 s
constexpr std::size_t kAhead = 4 * static_cast<std::size_t>(kSampleRate);
/// Enough to begin
constexpr std::size_t kEnough = static_cast<std::size_t>(kSampleRate) / 4;
/// Read at a time, in frames
constexpr std::size_t kPortion = 8192;

} // namespace

#if LCD_HAVE_MUSIC

bool readsMusic() {
    return true;
}

struct MusicStream::File {
    Sound_Sample* sample = nullptr;
    /// To our rate, both sides
    SDL_AudioStream* ours = nullptr;
    std::array<float, 2 * kPortion> portion{};
    /// Frames still to pass over, where the file can't be moved in
    std::size_t skip = 0;
    /// The file has been read to its end
    bool over = false;

    ~File() {
        SDL_DestroyAudioStream(ours);
        if (sample != nullptr)
            Sound_FreeSample(sample);
    }
};

bool MusicStream::work() {
    if (failed_.load(std::memory_order_relaxed) || finished_.load(std::memory_order_relaxed))
        return false;
    if (!file_) {
        file_ = std::make_unique<File>();
        const std::u8string name = path_.u8string();
        file_->sample = Sound_NewSampleFromFile(reinterpret_cast<const char*>(name.c_str()), nullptr, 65'536);
        if (file_->sample != nullptr) {
            // The library's own conversion leaves the rate as it is
            const SDL_AudioSpec wanted{SDL_AUDIO_F32, 2, kSampleRate};
            file_->ours = SDL_CreateAudioStream(&file_->sample->actual, &wanted);
        }
        if (file_->ours == nullptr) {
            failed_.store(true, std::memory_order_release);
            return false;
        }
        if (const Sint32 length = Sound_GetDuration(file_->sample); length > 0)
            length_.store(length / 1000.0, std::memory_order_release);
        if (from_ > 0.0 && Sound_Seek(file_->sample, static_cast<Uint32>(std::lround(from_ * 1000.0))) == 0) {
            Sound_Rewind(file_->sample);
            file_->skip = static_cast<std::size_t>(from_ * kSampleRate);
        }
        return true;
    }
    const std::size_t written = written_.load(std::memory_order_relaxed);
    if (written - read_.load(std::memory_order_acquire) + 2 * kPortion > kAhead)
        return false;
    int got = SDL_GetAudioStreamAvailable(file_->ours);
    if (got == 0 && !file_->over) {
        const Uint32 bytes = Sound_Decode(file_->sample);
        SDL_PutAudioStreamData(file_->ours, file_->sample->buffer, static_cast<int>(bytes));
        if ((file_->sample->flags & (SOUND_SAMPLEFLAG_EOF | SOUND_SAMPLEFLAG_ERROR)) != 0) {
            file_->over = true;
            SDL_FlushAudioStream(file_->ours);
        }
    }
    got = SDL_GetAudioStreamData(file_->ours, file_->portion.data(), sizeof(file_->portion));
    const float* frames = file_->portion.data();
    std::size_t count = static_cast<std::size_t>(std::max(0, got)) / (2 * sizeof(float));
    const bool last = file_->over && count == 0;
    const std::size_t passed = std::min(file_->skip, count);
    file_->skip -= passed;
    frames += 2 * passed;
    count -= passed;
    for (std::size_t i = 0; i < count; i++) {
        const std::size_t at = 2 * ((written + i) % kAhead);
        ring_[at] = frames[2 * i];
        ring_[at + 1] = frames[2 * i + 1];
    }
    written_.store(written + count, std::memory_order_release);
    if (last)
        finish();
    else if (written + count >= kEnough)
        ready_.store(true, std::memory_order_release);
    return true;
}

#else

bool readsMusic() {
    return false;
}

struct MusicStream::File {};

bool MusicStream::work() {
    failed_.store(true, std::memory_order_release);
    return false;
}

#endif

void MusicStream::finish() {
    // Nothing in it at all: not a file to play
    if (written_.load(std::memory_order_relaxed) == 0 && !(from_ > 0.0)) {
        failed_.store(true, std::memory_order_release);
        return;
    }
    file_.reset();
    finished_.store(true, std::memory_order_release);
    ready_.store(true, std::memory_order_release);
}

MusicStream::MusicStream(std::filesystem::path file, double from)
    : path_(std::move(file)), from_(std::max(0.0, from)), ring_(2 * kAhead) {}

MusicStream::~MusicStream() = default;

bool MusicStream::ended() const {
    return finished_.load(std::memory_order_acquire) &&
           read_.load(std::memory_order_acquire) == written_.load(std::memory_order_acquire);
}

double MusicStream::time() const {
    return from_ + static_cast<double>(read_.load(std::memory_order_acquire)) / kSampleRate;
}

std::optional<double> MusicStream::length() const {
    const double length = length_.load(std::memory_order_acquire);
    return length > 0.0 ? std::optional(length) : std::nullopt;
}

bool MusicStream::read(std::span<float> left, std::span<float> right) noexcept {
    const std::size_t at = read_.load(std::memory_order_relaxed);
    // Before what is written, or its end might be taken for a stretch not read yet
    const bool finished = finished_.load(std::memory_order_acquire);
    const std::size_t count = std::min(left.size(), written_.load(std::memory_order_acquire) - at);
    if (count == 0 || !ready() || (count < left.size() && !finished))
        return false;
    for (std::size_t i = 0; i < count; i++) {
        const std::size_t from = 2 * ((at + i) % kAhead);
        left[i] = ring_[from];
        right[i] = ring_[from + 1];
    }
    std::fill(left.begin() + static_cast<std::ptrdiff_t>(count), left.end(), 0.0f);
    std::fill(right.begin() + static_cast<std::ptrdiff_t>(count), right.end(), 0.0f);
    read_.store(at + count, std::memory_order_release);
    return true;
}

MusicReader::MusicReader() = default;

MusicReader::~MusicReader() {
    {
        const std::lock_guard hold(lock_);
        stop_ = true;
    }
    if (!thread_.joinable())
        return;
    wake_.notify_one();
    thread_.join();
    streams_.clear();
#if LCD_HAVE_MUSIC
    Sound_Quit();
#endif
}

std::shared_ptr<MusicStream> MusicReader::open(const std::filesystem::path& file, double from) {
    if (!thread_.joinable()) {
#if LCD_HAVE_MUSIC
        // (It begins SDL's sound too, and leaves it so)
        Sound_Init();
#endif
        thread_ = std::thread([this] { run(); });
    }
    auto stream = std::make_shared<MusicStream>(file, from);
    {
        const std::lock_guard hold(lock_);
        streams_.push_back(stream);
    }
    wake_.notify_one();
    return stream;
}

void MusicReader::run() {
    std::vector<std::shared_ptr<MusicStream>> mine;
    std::unique_lock hold(lock_);
    while (!stop_) {
        // Those that only the reader has left are done with
        mine.clear();
        std::erase_if(streams_, [](const std::shared_ptr<MusicStream>& it) { return it.use_count() == 1; });
        mine = streams_;
        hold.unlock();
        bool busy = false;
        for (const std::shared_ptr<MusicStream>& it : mine)
            busy = it->work() || busy;
        hold.lock();
        if (!busy && !stop_)
            // Soon enough: 4 s are ahead
            wake_.wait_for(hold, std::chrono::milliseconds(mine.empty() ? 1000 : 100));
    }
#if LCD_HAVE_MUSIC
    // What SDL keeps for a thread it didn't make
    SDL_CleanupTLS();
#endif
}

} // namespace lcd
