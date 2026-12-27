#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace lcd {

/// What only a picture from a KTX2 file has
struct Ktx2Extras {
    /// Its own smaller copies, each half the size of the one before (1 at least), packed as the picture; the card makes
    /// none of its own
    std::vector<std::vector<std::uint8_t>> smaller;
    /// Whether it says its colours are sRGB, which counts where a material has numbers: a colour always is
    bool srgb = false;
};

struct Image {
    /// How the pixels are stored: each on its own, or in blocks of 4 x 4 as graphics cards read them
    enum class Packing {
        /// Red, green, blue and alpha, a byte each, from the top left
        Rgba,
        /// 8 bytes a block, no alpha
        Bc1,
        /// 16 bytes a block
        Bc3,
        /// 16 bytes a block
        Bc7
    };

    int width = 0;
    int height = 0;
    std::vector<std::uint8_t> pixels;
    Packing packing = Packing::Rgba;
    std::optional<Ktx2Extras> ktx2 = std::nullopt;
};

/// @param file a whole JPEG, PNG, WebP or KTX2 file; of the last those with Basis Universal data (ETC1S or UASTC), which
/// come packed as the web version gives them to a desktop's card
/// @throws std::runtime_error when it is something else, damaged, or larger than any graphics card takes
Image decodeImage(std::span<const std::byte> file);

} // namespace lcd
