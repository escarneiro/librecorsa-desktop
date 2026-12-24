#include "render/occlusion.hpp"

#include "render/barrier.hpp"
#include "render/screen_pass.hpp"

#include <array>
#include <cmath>
#include <span>

namespace lcd {

namespace {

#include "shaders/occlusion.frag.h"
#include "shaders/occlusion_blur.frag.h"

constexpr VkFormat kFormat = VK_FORMAT_R16G16_SFLOAT;
constexpr VkImageUsageFlags kUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
constexpr VkDescriptorType kTexture = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
constexpr std::array kSizes{VkDescriptorPoolSize{kTexture, 3}};
constexpr std::array kBindings{
    VkDescriptorSetLayoutBinding{0, kTexture, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}};

/// As occlusion.frag has them
struct Constants {
    /// From a place in the picture (-1 to 1) at a distance of 1 m to metres right and up
    std::array<float, 2> metres;
    float shift;
    float nearest;
    /// Pixels for a metre at a distance of 1 m
    float pixels;
    std::int32_t samples;
};

} // namespace

Occlusion::Occlusion(const Device& device)
    : sampler_(device), descriptors_(device, 3, kSizes), layout_(descriptors_.layout(kBindings)),
      depths_(descriptors_.allocate(layout_)), foundSet_(descriptors_.allocate(layout_)),
      blurredSet_(descriptors_.allocate(layout_)), found_(device, kFormat, kUsage, VK_IMAGE_ASPECT_COLOR_BIT),
      blurred_(device, kFormat, kUsage, VK_IMAGE_ASPECT_COLOR_BIT),
      find_(device, screenPassOptions(occlusion_frag, kFormat, sizeof(Constants), layout_)),
      blur_(device, screenPassOptions(occlusion_blur_frag, kFormat, sizeof(std::array<float, 2>), layout_)) {}

void Occlusion::read(const Attachment& depths) {
    whole_ = depths.extent();
    const VkExtent2D size{(whole_.width + 1) / 2, (whole_.height + 1) / 2};
    found_.resize(size);
    blurred_.resize(size);
    const auto reads = [&](VkDescriptorSet set, const Attachment& from) {
        descriptors_.write(set, 0, kTexture,
                           VkDescriptorImageInfo{sampler_.handle(), from.view(), kShaderRead.layout});
    };
    reads(depths_, depths);
    reads(foundSet_, found_);
    reads(blurredSet_, blurred_);
}

void Occlusion::draw(VkCommandBuffer commands, const Camera& camera, int samples) const {
    const float half = std::tan(camera.fieldOfView / 2.0F);
    const auto width = static_cast<float>(whole_.width);
    const auto height = static_cast<float>(whole_.height);
    const Constants constants{
        {half * width / height, half}, 2.0F * camera.shiftX, Camera::kNearest, 0.5F * height / half, samples};
    screenPass(commands, found_, find_, depths_, std::as_bytes(std::span(&constants, 1)));
    const std::array across{1.0F / static_cast<float>(found_.extent().width), 0.0F};
    screenPass(commands, blurred_, blur_, foundSet_, std::as_bytes(std::span(across)));
    const std::array down{0.0F, 1.0F / static_cast<float>(found_.extent().height)};
    screenPass(commands, found_, blur_, blurredSet_, std::as_bytes(std::span(down)));
}

} // namespace lcd
