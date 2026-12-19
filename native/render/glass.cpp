#include "render/glass.hpp"

#include "render/barrier.hpp"
#include "render/rendering.hpp"
#include "render/scene_format.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace lcd {

namespace {

#include "shaders/glass_blur.frag.h"
#include "shaders/glass_down.frag.h"
#include "shaders/picture.vert.h"

constexpr std::uint32_t kShrink = 4;
/// Texels taken on each side at most, so that a big blur on a big screen stays cheap
constexpr int kMostReach = 48;

/// As glass.glsl has it (std140)
struct PaneBlock {
    std::array<std::int32_t, 4> count{};
    std::array<std::array<float, 4>, Glass::kMostPanes> rect{};
    std::array<std::array<float, 4>, Glass::kMostPanes> clip{};
    std::array<std::array<float, 4>, Glass::kMostPanes> look{};
};

struct BlurConstants {
    std::array<std::int32_t, 2> direction;
    float sigma;
    std::int32_t reach;
};

constexpr std::array kPoolSizes{VkDescriptorPoolSize{VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 3},
                                VkDescriptorPoolSize{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 8},
                                VkDescriptorPoolSize{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 8}};
constexpr std::array kSourceBinding{VkDescriptorSetLayoutBinding{0, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1,
                                                                 VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}};
constexpr std::array kPictureBindings{VkDescriptorSetLayoutBinding{0,
                                                                   VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
                                                                   1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
                                      VkDescriptorSetLayoutBinding{1, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1,
                                                                   VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}};

PipelineOptions passOptions(std::span<const std::uint32_t> fragment, const VkDescriptorSetLayout& layout,
                            std::uint32_t constantBytes) {
    PipelineOptions out;
    out.vertex = picture_vert;
    out.fragment = fragment;
    out.colourFormat = kSceneFormat;
    out.hasDepth = false;
    out.pushConstantBytes = constantBytes;
    out.pushConstantStages = VK_SHADER_STAGE_FRAGMENT_BIT;
    out.descriptors = std::span(&layout, 1);
    return out;
}

/// The other frame in flight may still read it: wait for that, and forget what is in it
constexpr ImageUse kAnyBefore{VK_IMAGE_LAYOUT_UNDEFINED, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                              VK_ACCESS_2_NONE};

VkSampler makeSampler(const Device& device) {
    VkSamplerCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    info.magFilter = VK_FILTER_LINEAR;
    info.minFilter = VK_FILTER_LINEAR;
    info.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
    info.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    info.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    info.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    VkSampler sampler = VK_NULL_HANDLE;
    check(vkCreateSampler(device.handle(), &info, nullptr, &sampler), "vkCreateSampler");
    return sampler;
}

} // namespace

Glass::Glass(const Device& device, std::size_t framesInFlight)
    : device_(device),
      blurred_(device, kSceneFormat, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
               VK_IMAGE_ASPECT_COLOR_BIT),
      across_(device, kSceneFormat, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
              VK_IMAGE_ASPECT_COLOR_BIT),
      sampler_(makeSampler(device)),
      descriptors_(device, static_cast<std::uint32_t>(3 + framesInFlight), kPoolSizes),
      sourceLayout_(descriptors_.layout(kSourceBinding)),
      pictureLayout_(descriptors_.layout(kPictureBindings)), fromScene_(descriptors_.allocate(sourceLayout_)),
      fromBlurred_(descriptors_.allocate(sourceLayout_)), fromAcross_(descriptors_.allocate(sourceLayout_)),
      paneCount_(framesInFlight, 0), blur_(framesInFlight, 0.0F),
      down_(device, passOptions(glass_down_frag, sourceLayout_, sizeof(float))),
      blurPass_(device, passOptions(glass_blur_frag, sourceLayout_, sizeof(BlurConstants))) {
    for (std::size_t i = 0; i < framesInFlight; i++) {
        panes_.push_back(std::make_unique<Buffer>(
            device_, sizeof(PaneBlock), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, Buffer::Memory::Shared));
        const PaneBlock none{};
        panes_.back()->write(std::as_bytes(std::span(&none, 1)));
        const VkDescriptorSet set = pictureSets_.emplace_back(descriptors_.allocate(pictureLayout_));
        descriptors_.write(set, 1, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,
                           VkDescriptorBufferInfo{panes_.back()->handle(), 0, VK_WHOLE_SIZE});
    }
}

Glass::~Glass() {
    vkDestroySampler(device_.handle(), sampler_, nullptr);
}

void Glass::read(const Attachment& scene) {
    const VkExtent2D size = scene.extent();
    const VkExtent2D small{std::max(1U, (size.width + kShrink - 1) / kShrink),
                           std::max(1U, (size.height + kShrink - 1) / kShrink)};
    blurred_.resize(small);
    across_.resize(small);
    ready_ = false;
    descriptors_.write(fromScene_, 0, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
                       VkDescriptorImageInfo{VK_NULL_HANDLE, scene.view(), kShaderRead.layout});
    descriptors_.write(fromBlurred_, 0, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
                       VkDescriptorImageInfo{VK_NULL_HANDLE, blurred_.view(), kShaderRead.layout});
    descriptors_.write(fromAcross_, 0, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
                       VkDescriptorImageInfo{VK_NULL_HANDLE, across_.view(), kShaderRead.layout});
    for (const VkDescriptorSet set : pictureSets_)
        descriptors_.write(set, 0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
                           VkDescriptorImageInfo{sampler_, blurred_.view(), kShaderRead.layout});
}

void Glass::prepare(std::size_t frame, std::span<const GlassPane> panes, float blur) {
    PaneBlock block{};
    const std::size_t count = std::min(panes.size(), kMostPanes);
    block.count[0] = static_cast<std::int32_t>(count);
    for (std::size_t i = 0; i < count; i++) {
        block.rect[i] = panes[i].rect;
        block.clip[i] = panes[i].clip;
        block.look[i] = {panes[i].radius, std::clamp(panes[i].opacity, 0.0F, 1.0F), 0.0F, 0.0F};
    }
    panes_[frame]->write(std::as_bytes(std::span(&block, 1)));
    paneCount_[frame] = count;
    blur_[frame] = blur;
}

void Glass::pass(VkCommandBuffer commands, const Pipeline& pipeline, VkDescriptorSet source,
                 const Attachment& target, std::span<const std::byte> constants) const {
    VkRenderingAttachmentInfo colour{};
    colour.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
    colour.imageView = target.view();
    colour.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    colour.loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    colour.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    beginRendering(commands, target.extent(), colour, nullptr);
    pipeline.bind(commands);
    vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline.layout(), 0, 1, &source, 0,
                            nullptr);
    vkCmdPushConstants(commands, pipeline.layout(), VK_SHADER_STAGE_FRAGMENT_BIT, 0,
                       static_cast<std::uint32_t>(constants.size()), constants.data());
    vkCmdDraw(commands, 3, 1, 0, 0);
    vkCmdEndRendering(commands);
}

void Glass::draw(VkCommandBuffer commands, std::size_t frame, float exposure) {
    if (paneCount_[frame] == 0) {
        // The picture's pass binds it all the same
        if (!ready_)
            transition(commands, blurred_.image(), VK_IMAGE_ASPECT_COLOR_BIT, kAnyBefore, kShaderRead);
        ready_ = true;
        return;
    }
    ready_ = true;
    const float sigma = blur_[frame] / static_cast<float>(kShrink);
    const int reach = std::clamp(static_cast<int>(std::ceil(3.0F * sigma)), 0, kMostReach);

    transition(commands, blurred_.image(), VK_IMAGE_ASPECT_COLOR_BIT, kAnyBefore, kColourTarget);
    pass(commands, down_, fromScene_, blurred_, std::as_bytes(std::span(&exposure, 1)));
    transition(commands, blurred_.image(), VK_IMAGE_ASPECT_COLOR_BIT, kColourTarget, kShaderRead);
    if (reach == 0)
        return;
    transition(commands, across_.image(), VK_IMAGE_ASPECT_COLOR_BIT, kAnyBefore, kColourTarget);
    const BlurConstants across{{1, 0}, sigma, reach};
    pass(commands, blurPass_, fromBlurred_, across_, std::as_bytes(std::span(&across, 1)));
    transition(commands, across_.image(), VK_IMAGE_ASPECT_COLOR_BIT, kColourTarget, kShaderRead);
    transition(commands, blurred_.image(), VK_IMAGE_ASPECT_COLOR_BIT, kShaderRead, kColourTarget);
    const BlurConstants down{{0, 1}, sigma, reach};
    pass(commands, blurPass_, fromAcross_, blurred_, std::as_bytes(std::span(&down, 1)));
    transition(commands, blurred_.image(), VK_IMAGE_ASPECT_COLOR_BIT, kColourTarget, kShaderRead);
}

} // namespace lcd
