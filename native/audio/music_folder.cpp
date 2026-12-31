#include "audio/music_folder.hpp"

#include <algorithm>
#include <array>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

namespace lcd {

namespace {

namespace fs = std::filesystem;

constexpr std::array<std::pair<const char*, MusicPool>, 3> kFolders{
    {{"menu", MusicPool::Menu}, {"race", MusicPool::Race}, {"results", MusicPool::Results}}};

std::string text(const fs::path& path) {
    const std::u8string of = path.u8string();
    return {of.begin(), of.end()};
}

bool isMusic(const fs::path& file) {
    std::string ending = text(file.extension());
    std::ranges::transform(ending, ending.begin(),
                           [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; });
    constexpr std::array<std::string_view, 4> kEndings{".mp3", ".ogg", ".flac", ".wav"};
    return std::ranges::find(kEndings, ending) != kEndings.end();
}

std::vector<fs::path> filesIn(const fs::path& folder) {
    std::vector<fs::path> out;
    std::error_code error;
    for (fs::directory_iterator it(folder, error), end; !error && it != end; it.increment(error)) {
        std::error_code unknown;
        if (it->is_regular_file(unknown) && isMusic(it->path()))
            out.push_back(it->path());
    }
    std::ranges::sort(out);
    return out;
}

} // namespace

std::vector<MusicFile> musicIn(const fs::path& folder) {
    std::vector<MusicFile> out;
    const std::vector<fs::path> named = filesIn(folder);
    for (const MusicTrack& track : musicCatalog()) {
        const auto found =
            std::ranges::find_if(named, [&](const fs::path& it) { return text(it.stem()) == track.id; });
        if (found != named.end())
            out.push_back({track, *found});
    }
    for (const auto& [name, pool] : kFolders)
        for (const fs::path& file : filesIn(folder / name)) {
            const std::string title = text(file.stem());
            const std::string id = std::string(name) + "/" + title;
            // The same piece as another kind of file
            if (std::ranges::any_of(out, [&](const MusicFile& it) { return it.track.id == id; }))
                continue;
            MusicTrack track;
            track.id = id;
            track.title = title;
            track.pool = pool;
            out.push_back({std::move(track), file});
        }
    return out;
}

bool makeMusicFolder(const fs::path& folder) {
    std::error_code error;
    for (const auto& [name, pool] : kFolders)
        fs::create_directories(folder / name, error);
    return fs::is_directory(folder / kFolders[0].first, error);
}

} // namespace lcd
