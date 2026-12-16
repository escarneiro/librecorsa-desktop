#include "content/image.hpp"

#include <stb_image.h>

#include <limits>
#include <memory>
#include <stdexcept>
#include <string>

namespace lcd {

namespace {

/// Vulkan cards of today take this much. Keeps a small, hostile file from asking for gigabytes.
constexpr int kLargestSide = 16'384;
constexpr int kChannels = 4;

[[noreturn]] void fail(const std::string& why) {
    throw std::runtime_error("Can't read the picture: " + why);
}

} // namespace

Image decodeImage(std::span<const std::byte> file) {
    if (file.size() > static_cast<std::size_t>(std::numeric_limits<int>::max()))
        fail("too large");
    const auto* bytes = reinterpret_cast<const stbi_uc*>(file.data());
    const int size = static_cast<int>(file.size());
    Image image;
    int channels = 0;
    if (stbi_info_from_memory(bytes, size, &image.width, &image.height, &channels) == 0)
        fail(stbi_failure_reason());
    if (image.width < 1 || image.height < 1 || image.width > kLargestSide || image.height > kLargestSide)
        fail(std::to_string(image.width) + " x " + std::to_string(image.height) + " pixels");
    const std::unique_ptr<stbi_uc, decltype(&stbi_image_free)> pixels(
        stbi_load_from_memory(bytes, size, &image.width, &image.height, &channels, kChannels),
        &stbi_image_free);
    if (!pixels)
        fail(stbi_failure_reason());
    const auto count =
        static_cast<std::size_t>(image.width) * static_cast<std::size_t>(image.height) * kChannels;
    image.pixels.assign(pixels.get(), pixels.get() + count);
    return image;
}

} // namespace lcd
