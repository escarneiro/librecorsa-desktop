#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace lcd {

struct Image {
    int width = 0;
    int height = 0;
    /// Red, green, blue and alpha, a byte each, from the top left
    std::vector<std::uint8_t> pixels;
};

/// @param file a whole JPEG, PNG or WebP file
/// @throws std::runtime_error when it is something else, damaged, or larger than any graphics card takes
Image decodeImage(std::span<const std::byte> file);

} // namespace lcd
