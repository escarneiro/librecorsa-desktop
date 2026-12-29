#pragma once

#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>

namespace lcd {

/// None when it isn't there, can't be read, or is bigger than `most`
std::optional<std::string> contentsOf(const std::filesystem::path& file, std::size_t most);

/// Writes it whole or not at all, and its folder first if there is none
/// @throws std::runtime_error when it can't be written
void writeWhole(const std::filesystem::path& file, const std::string& text);

} // namespace lcd
