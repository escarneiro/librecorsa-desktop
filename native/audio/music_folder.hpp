#pragma once

// The player's own folder of music: the soundtrack's pieces by their names (`air.mp3`), and any others in the
// folders `menu`, `race` and `results`.

#include "audio/music_catalog.hpp"

#include <filesystem>
#include <vector>

namespace lcd {

struct MusicFile {
    MusicTrack track;
    std::filesystem::path file;

    bool operator==(const MusicFile&) const = default;
};

/// The soundtrack's first, in its order. A piece of one's own is called as its file is; its id has its folder
/// before it ("menu/My song").
/// Nothing without the folder.
std::vector<MusicFile> musicIn(const std::filesystem::path& folder);

/// Makes the folder and those in it
/// @return whether they are there
bool makeMusicFolder(const std::filesystem::path& folder);

} // namespace lcd
