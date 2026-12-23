#pragma once

#include "content/image.hpp"

namespace lcd {

/// Vulkan cards of today take pictures of this many pixels a side. Keeps a small, hostile file from asking for
/// gigabytes.
constexpr int kLargestSide = 16'384;

/// By its first bytes
bool isKtx2(std::span<const std::byte> file);

/// The picture as the web version's loader for desktops has it (render/ktx2.ts): ETC1S as BC1, or BC3 with alpha; UASTC
/// as BC7; and plain where the sizes don't fit blocks
/// @param file a whole KTX2 file
/// @throws std::runtime_error when it is damaged, too large, or holds anything but one ETC1S or UASTC picture
Image decodeKtx2(std::span<const std::byte> file);

} // namespace lcd
