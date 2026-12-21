#include "content/image.hpp"

#include <stb_image.h>
#include <webp/decode.h>

#include <cstring>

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

bool isWebp(std::span<const std::byte> file) {
    return file.size() >= 12 && std::memcmp(file.data(), "RIFF", 4) == 0 && std::memcmp(file.data() + 8, "WEBP", 4) == 0;
}

Image decodeWebp(std::span<const std::byte> file) {
    const auto* bytes = reinterpret_cast<const std::uint8_t*>(file.data());
    Image image;
    if (WebPGetInfo(bytes, file.size(), &image.width, &image.height) == 0)
        fail("a damaged WebP picture");
    if (image.width < 1 || image.height < 1 || image.width > kLargestSide || image.height > kLargestSide)
        fail(std::to_string(image.width) + " x " + std::to_string(image.height) + " pixels");
    const auto count =
        static_cast<std::size_t>(image.width) * static_cast<std::size_t>(image.height) * kChannels;
    image.pixels.resize(count);
    if (WebPDecodeRGBAInto(bytes, file.size(), image.pixels.data(), count, image.width * kChannels) == nullptr)
        fail("a damaged WebP picture");
    return image;
}

} // namespace

Image decodeImage(std::span<const std::byte> file) {
    if (file.size() > static_cast<std::size_t>(std::numeric_limits<int>::max()))
        fail("too large");
    if (isWebp(file))
        return decodeWebp(file);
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
