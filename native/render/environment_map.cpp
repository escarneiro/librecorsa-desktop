#include "render/environment_map.hpp"

#include <array>
#include <cmath>

namespace lcd {

namespace {

#include "shaders/filter_cube.comp.h"
#include "shaders/mend_cube.comp.h"

// As Three.js has them: from 256 pixels wide to 8
constexpr std::uint32_t kSize = 256;
constexpr std::uint32_t kLevels = 6;
/// Of the sharp picture that the others are made from: down to one pixel
constexpr std::uint32_t kSourceLevels = 9;
/// The roughest levels are made from every pixel of a copy this wide
constexpr std::uint32_t kWholeLevels = 3;
constexpr std::int32_t kWholeSize = 16;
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
constexpr ImageUse kMended{VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
                           VK_ACCESS_2_SHADER_STORAGE_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT};
constexpr ImageUse kDrawn{VK_IMAGE_LAYOUT_GENERAL, kColourTarget.stage, kColourTarget.access};
constexpr ImageUse kLookedUp{VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
                             VK_ACCESS_2_SHADER_SAMPLED_READ_BIT};
constexpr ImageUse kCopied{VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                           VK_ACCESS_2_TRANSFER_READ_BIT | VK_ACCESS_2_TRANSFER_WRITE_BIT};

/// Makes every level from the first
void shrink(VkCommandBuffer commands, const ComputedImage& image, const ImageUse& made) {
    transition(commands, image.image(), image.range(), made, kCopied);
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

constexpr std::array kPool{VkDescriptorPoolSize{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, kLevels + 1},
                           VkDescriptorPoolSize{VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, kLevels + 1}};
constexpr std::array kBindings{VkDescriptorSetLayoutBinding{0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1,
                                                            VK_SHADER_STAGE_COMPUTE_BIT, nullptr},
                               VkDescriptorSetLayoutBinding{1, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1,
                                                            VK_SHADER_STAGE_COMPUTE_BIT, nullptr}};

} // namespace

EnvironmentMap::EnvironmentMap(const Device& device, MadeBy by)
    : by_(by), sharp_(device, ComputedImage::Shape::Cube, kSize, kSourceLevels, by == MadeBy::Drawing),
      blurred_(device, ComputedImage::Shape::Cube, kSize, kLevels), descriptors_(device, kLevels + 1, kPool),
      layout_(descriptors_.layout(kBindings)),
      filter_(device, filter_cube_comp, layout_, sizeof(FilterLevel)) {
    for (std::uint32_t i = 0; i < kLevels; i++) {
        const VkDescriptorSet set = sets_.emplace_back(descriptors_.allocate(layout_));
        descriptors_.write(set, 0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
                           sharp_.reading(VK_IMAGE_LAYOUT_GENERAL));
        descriptors_.write(set, 1, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, blurred_.writing(i));
    }
    if (by != MadeBy::Drawing)
        return;
    mend_.emplace(device, mend_cube_comp, layout_, 0);
    mendSet_ = descriptors_.allocate(layout_);
    descriptors_.write(mendSet_, 1, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, sharp_.writing(0));
}

void EnvironmentMap::begin(VkCommandBuffer commands) const {
    // Whatever it shows goes; blur() may have just read it
    ImageUse before = blurredBefore_ ? kLookedUp : kFresh;
    before.layout = kFresh.layout;
    transition(commands, sharp_.image(), sharp_.range(), before,
               by_ == MadeBy::Computing ? kComputed : kDrawn);
}

void EnvironmentMap::beginSide(VkCommandBuffer commands, std::uint32_t side) const {
    // The other levels, too, were last read by the filter; blur() waits for those
    transition(commands, sharp_.image(), {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, side, 1}, kLookedUp, kDrawn);
}

void EnvironmentMap::endSide(VkCommandBuffer commands, std::uint32_t side) const {
    transition(commands, sharp_.image(), {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, side, 1}, kDrawn, kDrawn);
}

void EnvironmentMap::blur(VkCommandBuffer commands) {
    if (mend_) {
        transition(commands, sharp_.image(), sharp_.range(), kDrawn, kMended);
        mend_->run(commands, mendSet_, {}, kSize / kGroup);
    }
    shrink(commands, sharp_, mend_ ? kMended : kComputed);
    transition(commands, blurred_.image(), blurred_.range(), blurredBefore_ ? kShaderRead : kFresh,
               kComputed);
    blurredBefore_ = true;
    for (std::uint32_t i = 0; i < kLevels; i++) {
        const float share = static_cast<float>(i) / static_cast<float>(kLevels - 1);
        const FilterLevel constants{1.0F - std::sqrt(1.0F - share),
                                    i >= kLevels - kWholeLevels ? kWholeSize : 0};
        filter_.run(commands, sets_[i], std::as_bytes(std::span(&constants, 1)),
                    ((kSize >> i) + kGroup - 1) / kGroup);
    }
    transition(commands, blurred_.image(), blurred_.range(), kComputed, kShaderRead);
}

} // namespace lcd
