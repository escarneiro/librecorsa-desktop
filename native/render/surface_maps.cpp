#include "render/surface_maps.hpp"

#include "content/image.hpp"
#include "embedded/kAsphaltDetail.hpp"
#include "embedded/kConcreteDetail.hpp"
#include "embedded/kGrassDetail.hpp"
#include "embedded/kGravelDetail.hpp"
#include "embedded/kKerbDetail.hpp"

#include <array>
#include <span>

namespace lcd {

namespace {

/// In the order of SurfaceKind, from Asphalt on
constexpr std::array<SurfaceLook, 5> kLooks{{
    {2.0F, 3.0F, 0.12F, 0.22F, 25.0F, 80.0F},
    {2.0F, 3.0F, 0.22F, 0.14F, 25.0F, 80.0F},
    {2.0F, 0.8F, 0.08F, 0.0F, 30.0F, 110.0F},
    {2.0F, 1.0F, 0.05F, 0.0F, 30.0F, 110.0F},
    {2.5F, 2.5F, 0.15F, 0.18F, 25.0F, 90.0F},
}};

} // namespace

const SurfaceLook& surfaceLook(SurfaceKind kind) {
    return kLooks.at(static_cast<std::size_t>(kind) - 1);
}

SurfaceMaps::SurfaceMaps(const Device& device) {
    Upload upload(device);
    const auto add = [&](const Image& picture) {
        maps_.push_back(
            std::make_unique<TextureImage>(device, upload, picture, Texture{}, TextureImage::Holds::Data));
    };
    add(Image{1, 1, {128, 128, 128, 255}});
    for (const std::span<const unsigned char> file :
         {std::span<const unsigned char>(kAsphaltDetail), std::span<const unsigned char>(kKerbDetail),
          std::span<const unsigned char>(kGravelDetail), std::span<const unsigned char>(kGrassDetail),
          std::span<const unsigned char>(kConcreteDetail)})
        add(decodeImage(std::as_bytes(file)));
    upload.finish();
}

VkDescriptorImageInfo SurfaceMaps::descriptor(SurfaceKind kind) const {
    return maps_.at(static_cast<std::size_t>(kind))->descriptor();
}

} // namespace lcd
