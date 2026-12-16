#pragma once

#include "sim/track_data.hpp"

#include <filesystem>
#include <string>
#include <string_view>

namespace lcd {

/// A circuit's `track_data.json`, in the format the web version reads. Throws std::runtime_error saying what
/// is wrong with it. `id` is its folder's name.
TrackData parseTrack(std::string_view json, std::string id);
TrackData loadTrack(const std::filesystem::path& file);

} // namespace lcd
