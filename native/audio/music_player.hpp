#pragma once

// The music playing on the system's device. The device is opened with the first piece, and rests when nothing
// has sounded for a while.

#include "audio/music.hpp"
#include "audio/music_file.hpp"
#include "audio/music_folder.hpp"
#include "audio/output.hpp"
#include "core/queue.hpp"

#include <array>
#include <atomic>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace lcd {

/// All of it from one thread, the interface's
class MusicPlayer {
public:
    /// @param problem told in words, once, when nothing can be played: the music is off from then on
    explicit MusicPlayer(std::function<void(const std::string&)> problem);
    ~MusicPlayer();
    MusicPlayer(const MusicPlayer&) = delete;
    MusicPlayer& operator=(const MusicPlayer&) = delete;

    void setFiles(std::vector<MusicFile> files);
    const std::vector<MusicFile>& files() const;
    void setLevels(const MusicLevels& levels);
    /// Each frame, before the cue is set
    /// @param now s, on any clock
    void update(double now);

    /// What is asked of it. Its levels go through `setLevels`
    Music& music() { return *music_; }
    const Music& music() const { return *music_; }

    /// For the tests: the device makes no sound now
    bool resting() const;

private:
    class Decks;

    std::function<void(const std::string&)> problem_;
    std::unique_ptr<Decks> decks_;
    std::unique_ptr<Music> music_;
    MusicLevels levels_;
    /// `problem` has been told
    bool told_ = false;
};

} // namespace lcd
