#pragma once

// The soundtrack: the web version's list (src/lib/audio/music-catalog.ts), old recordings that are free for
// everybody. The files are hosted on librecorsa.org and don't come with the program: the player adds them, or
// others, to a folder of their own (music_folder.hpp).

#include <optional>
#include <string>
#include <vector>

namespace lcd {

/// Where in the game a piece plays: each belongs to one. The show's is the one before a career's round.
enum class MusicPool { Menu, Race, Results, Show };
inline constexpr int kMusicPools = 4;

struct MusicTrack {
    /// Its file's name without the ending, and what the settings know it by
    std::string id;
    std::string title;
    std::string composer;
    std::string performer;
    MusicPool pool = MusicPool::Menu;
    /// What it lacks to be as loud as the others
    double gainDb = 0.0;
    /// Where it is played from (s), past silence or a quiet opening
    double start = 0.0;
    /// Where silence follows it (s); none: at the file's end
    std::optional<double> end;
    /// One of these is the first heard in the menus
    bool opener = false;
    std::string licence;
    std::string source;

    bool operator==(const MusicTrack&) const = default;
};

const std::vector<MusicTrack>& musicCatalog();

} // namespace lcd
