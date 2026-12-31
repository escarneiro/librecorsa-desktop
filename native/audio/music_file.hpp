#pragma once

// A piece of music read from its file as it plays: a thread of its own fills a few seconds ahead, and the
// sound thread takes from them.

#include "audio/music_mix.hpp"

#include <atomic>
#include <condition_variable>
#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>
#include <vector>

namespace lcd {

/// Whether this build can (it needs SDL3_sound when built)
bool readsMusic();

/// One playing of a file from some place in it
class MusicStream : public MusicSource {
public:
    MusicStream(std::filesystem::path file, double from);
    ~MusicStream() override;
    MusicStream(const MusicStream&) = delete;
    MusicStream& operator=(const MusicStream&) = delete;

    // From any thread

    /// Enough is there to begin
    bool ready() const { return ready_.load(std::memory_order_acquire); }
    /// It isn't a file that can be played
    bool failed() const { return failed_.load(std::memory_order_acquire); }
    /// All of it has been heard
    bool ended() const;
    /// In the file (s)
    double time() const;
    /// The file's length (s), if it is known
    std::optional<double> length() const;

    /// The sound thread's
    bool read(std::span<float> left, std::span<float> right) noexcept override;

    /// The reading thread's: opens it, or reads a little further
    /// @return false when there is nothing to do now
    bool work();

private:
    struct File;

    void finish();

    std::filesystem::path path_;
    double from_;
    std::unique_ptr<File> file_;
    /// Left, right
    std::vector<float> ring_;
    std::atomic<std::size_t> written_ = 0;
    std::atomic<std::size_t> read_ = 0;
    std::atomic<bool> ready_ = false;
    std::atomic<bool> failed_ = false;
    std::atomic<bool> finished_ = false;
    std::atomic<double> length_ = -1.0;
};

/// The thread that reads them
class MusicReader {
public:
    MusicReader();
    ~MusicReader();
    MusicReader(const MusicReader&) = delete;
    MusicReader& operator=(const MusicReader&) = delete;

    /// It is read until nobody else has it
    std::shared_ptr<MusicStream> open(const std::filesystem::path& file, double from);

private:
    void run();

    std::mutex lock_;
    std::condition_variable wake_;
    std::vector<std::shared_ptr<MusicStream>> streams_;
    bool stop_ = false;
    std::thread thread_;
};

} // namespace lcd
