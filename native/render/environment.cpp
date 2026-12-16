#include "render/environment.hpp"

#include "render/barrier.hpp"
#include "render/descriptors.hpp"
#include "render/pipeline.hpp"
#include "render/upload.hpp"

#include <array>
#include <cmath>
#include <initializer_list>

namespace lcd {

namespace {

#include "shaders/filter_cube.comp.h"
#include "shaders/reflection_table.comp.h"
#include "shaders/sky_cube.comp.h"

// As Three.js has them: from 256 pixels wide to 8
constexpr std::uint32_t kSize = 256;
constexpr std::uint32_t kLevels = 6;
/// Of the sharp picture that the others are made from: down to one pixel
constexpr std::uint32_t kSourceLevels = 9;
/// The roughest levels are made from every pixel of a copy this wide
constexpr std::uint32_t kWholeLevels = 3;
constexpr std::int32_t kWholeSize = 16;
constexpr std::uint32_t kTableSize = 16;
/// Pixels that one run of the shaders makes
constexpr std::uint32_t kGroup = 8;

/// As in filter_cube.comp
struct FilterLevel {
    float roughness;
    std::int32_t wholeSize;
};

constexpr ImageUse kFresh{VK_IMAGE_LAYOUT_UNDEFINED, VK_PIPELINE_STAGE_2_NONE, VK_ACCESS_2_NONE};
constexpr ImageUse kComputed{VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
                             VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT};
constexpr ImageUse kLookedUp{VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
                             VK_ACCESS_2_SHADER_SAMPLED_READ_BIT};
constexpr ImageUse kCopied{VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                           VK_ACCESS_2_TRANSFER_READ_BIT | VK_ACCESS_2_TRANSFER_WRITE_BIT};

/// Makes every level from the first
void shrink(VkCommandBuffer commands, const ComputedImage& image) {
    transition(commands, image.image(), image.range(), kComputed, kCopied);
    for (std::uint32_t i = 1; i < image.levels(); i++) {
        const auto corner = [&](std::uint32_t level) {
            const auto size = static_cast<std::int32_t>(image.size() >> level);
            return VkOffset3D{size, size, 1};
        };
        VkImageBlit half{};
        half.srcSubresource = image.level(i - 1);
        half.srcOffsets[1] = corner(i - 1);
        half.dstSubresource = image.level(i);
        half.dstOffsets[1] = corner(i);
        vkCmdBlitImage(commands, image.image(), kCopied.layout, image.image(), kCopied.layout, 1, &half,
                       VK_FILTER_LINEAR);
        transition(commands, image.image(), image.range(), kCopied, kCopied);
    }
    transition(commands, image.image(), image.range(), kCopied, kLookedUp);
}

} // namespace

Environment::Environment(const Device& device, const Daylight& daylight)
    : surroundings_(device, ComputedImage::Shape::Cube, kSize, kLevels),
      table_(device, ComputedImage::Shape::Flat, kTableSize, 1) {
    const ComputedImage sharp(device, ComputedImage::Shape::Cube, kSize, kSourceLevels);

    // One set for each thing written: the sharp picture, the table, and each level
    constexpr std::uint32_t sets = kLevels + 2;
    const std::array sizes{VkDescriptorPoolSize{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, sets},
                           VkDescriptorPoolSize{VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, sets}};
    Descriptors descriptors(device, sets, sizes);
    const std::array bindings{VkDescriptorSetLayoutBinding{0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1,
                                                           VK_SHADER_STAGE_COMPUTE_BIT, nullptr},
                              VkDescriptorSetLayoutBinding{1, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1,
                                                           VK_SHADER_STAGE_COMPUTE_BIT, nullptr}};
    const VkDescriptorSetLayout layout = descriptors.layout(bindings);
    const ComputePipeline makeSky(device, sky_cube_comp, layout, sizeof(Daylight));
    const ComputePipeline makeTable(device, reflection_table_comp, layout, 0);
    const ComputePipeline filter(device, filter_cube_comp, layout, sizeof(FilterLevel));

    Upload work(device);
    const VkCommandBuffer commands = work.commands();
    const auto run = [&](const ComputePipeline& pipeline, const ComputedImage& to, std::uint32_t level,
                         std::span<const std::byte> constants) {
        const VkDescriptorSet set = descriptors.allocate(layout);
        descriptors.write(set, 0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
                          sharp.reading(VK_IMAGE_LAYOUT_GENERAL));
        descriptors.write(set, 1, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, to.writing(level));
        const std::uint32_t groups = ((to.size() >> level) + kGroup - 1) / kGroup;
        pipeline.run(commands, set, constants, groups);
    };

    for (const ComputedImage* image :
         std::initializer_list<const ComputedImage*>{&sharp, &surroundings_, &table_})
        transition(commands, image->image(), image->range(), kFresh, kComputed);
    run(makeTable, table_, 0, {});
    run(makeSky, sharp, 0, std::as_bytes(std::span(&daylight, 1)));
    shrink(commands, sharp);
    for (std::uint32_t i = 0; i < kLevels; i++) {
        const float share = static_cast<float>(i) / static_cast<float>(kLevels - 1);
        const FilterLevel constants{1.0F - std::sqrt(1.0F - share),
                                    i >= kLevels - kWholeLevels ? kWholeSize : 0};
        run(filter, surroundings_, i, std::as_bytes(std::span(&constants, 1)));
    }
    for (const ComputedImage* image : std::initializer_list<const ComputedImage*>{&surroundings_, &table_})
        transition(commands, image->image(), image->range(), kComputed, kShaderRead);
    work.finish();
}

VkDescriptorImageInfo Environment::surroundings() const {
    return surroundings_.reading(kShaderRead.layout);
}

VkDescriptorImageInfo Environment::reflectionTable() const {
    return table_.reading(kShaderRead.layout);
}

} // namespace lcd
