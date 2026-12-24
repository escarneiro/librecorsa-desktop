#include "render/bloom.hpp"

#include "render/barrier.hpp"
#include "render/scene_format.hpp"
#include "render/screen_pass.hpp"

#include <algorithm>
#include <array>

namespace lcd {

namespace {

#include "shaders/bloom_bright.frag.h"
#include "shaders/bloom_down.frag.h"
#include "shaders/bloom_up.frag.h"

constexpr std::size_t kLevels = 5;
constexpr std::uint32_t kPasses = 2 * kLevels;

constexpr VkDescriptorType kTexture = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
constexpr VkImageUsageFlags kUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
constexpr std::array kSizes{VkDescriptorPoolSize{kTexture, 2 * kPasses}};
constexpr std::array kBindings{
    VkDescriptorSetLayoutBinding{0, kTexture, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
    VkDescriptorSetLayoutBinding{1, kTexture, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}};

std::uint32_t half(std::uint32_t side) {
    return std::max(1U, (side + 1) / 2);
}

} // namespace

Bloom::Bloom(const Device& device)
    : device_(device), sampler_(device), descriptors_(device, kPasses, kSizes),
      layout_(descriptors_.layout(kBindings)),
      bright_(device, kSceneFormat, kUsage, VK_IMAGE_ASPECT_COLOR_BIT),
      select_(device, screenPassOptions(bloom_bright_frag, kSceneFormat, sizeof(float), layout_)),
      shrink_(device, screenPassOptions(bloom_down_frag, kSceneFormat, 0, layout_)),
      grow_(device, screenPassOptions(bloom_up_frag, kSceneFormat, 0, layout_)) {
    for (std::size_t i = 0; i < kLevels; i++)
        down_.push_back(
            std::make_unique<Attachment>(device_, kSceneFormat, kUsage, VK_IMAGE_ASPECT_COLOR_BIT));
    for (std::size_t i = 0; i + 1 < kLevels; i++)
        up_.push_back(std::make_unique<Attachment>(device_, kSceneFormat, kUsage, VK_IMAGE_ASPECT_COLOR_BIT));
    for (std::uint32_t i = 0; i < kPasses; i++)
        sets_.push_back(descriptors_.allocate(layout_));
}

void Bloom::read(const Attachment& scene) {
    VkExtent2D size = scene.extent();
    bright_.resize(size);
    for (std::size_t i = 0; i < kLevels; i++) {
        size = {half(size.width), half(size.height)};
        down_[i]->resize(size);
        if (i < up_.size())
            up_[i]->resize(size);
    }
    auto set = sets_.begin();
    const auto reads = [&](const Attachment& first, const Attachment& second) {
        for (std::uint32_t binding = 0; const Attachment* from : {&first, &second})
            descriptors_.write(*set, binding++, kTexture,
                               VkDescriptorImageInfo{sampler_.handle(), from->view(), kShaderRead.layout});
        ++set;
    };
    reads(scene, scene);
    const Attachment* last = &bright_;
    for (const auto& to : down_) {
        reads(*last, *last);
        last = to.get();
    }
    for (std::size_t i = up_.size(); i-- > 0;) {
        reads(*last, *down_[i]);
        last = up_[i].get();
    }
}

void Bloom::draw(VkCommandBuffer commands, float from) const {
    auto set = sets_.begin();
    screenPass(commands, bright_, select_, *set++, std::as_bytes(std::span(&from, 1)));
    for (const auto& to : down_)
        screenPass(commands, *to, shrink_, *set++, {});
    for (std::size_t i = up_.size(); i-- > 0;)
        screenPass(commands, *up_[i], grow_, *set++, {});
}

} // namespace lcd
