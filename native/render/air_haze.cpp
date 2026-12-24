#include "render/air_haze.hpp"

#include "render/barrier.hpp"
#include "render/rendering.hpp"
#include "render/scene_format.hpp"
#include "render/screen_pass.hpp"

#include <array>
#include <span>

namespace lcd {

namespace {

#include "shaders/haze.frag.h"

constexpr VkDescriptorType kTexture = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
constexpr std::uint32_t kDepths = Atmosphere::kBindings;
constexpr std::array kSizes{VkDescriptorPoolSize{kTexture, kDepths + 1}};

/// As in haze.frag
struct View {
    PictureRays rays;
    HazeLook look;
};

std::array<VkDescriptorSetLayoutBinding, kDepths + 1> bindings() {
    const auto tables = Atmosphere::bindings(VK_SHADER_STAGE_FRAGMENT_BIT);
    return {tables[0], tables[1], tables[2],
            VkDescriptorSetLayoutBinding{kDepths, kTexture, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}};
}

PipelineOptions options(const VkDescriptorSetLayout& layout) {
    PipelineOptions out = screenPassOptions(haze_frag, kSceneFormat, sizeof(View), layout);
    out.blend = Pipeline::Blend::Through;
    return out;
}

} // namespace

AirHaze::AirHaze(const Device& device, const Atmosphere& atmosphere)
    : sampler_(device), descriptors_(device, 1, kSizes), layout_(descriptors_.layout(bindings())),
      set_(descriptors_.allocate(layout_)), pipeline_(device, options(layout_)) {
    atmosphere.write(descriptors_, set_);
}

void AirHaze::read(const Attachment& depths) {
    descriptors_.write(set_, kDepths, kTexture,
                       VkDescriptorImageInfo{sampler_.handle(), depths.view(), kShaderRead.layout});
}

void AirHaze::draw(VkCommandBuffer commands, const Attachment& scene, const Camera& camera,
                   const HazeLook& look) const {
    transition(commands, scene.image(), VK_IMAGE_ASPECT_COLOR_BIT, kShaderRead, kColourTarget);
    VkRenderingAttachmentInfo colour{};
    colour.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
    colour.imageView = scene.view();
    colour.imageLayout = kColourTarget.layout;
    colour.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
    colour.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    beginRendering(commands, scene.extent(), colour, nullptr);
    pipeline_.bind(commands);
    vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline_.layout(), 0, 1, &set_, 0,
                            nullptr);
    const VkExtent2D size = scene.extent();
    View view{pictureRays(camera, static_cast<float>(size.width) / static_cast<float>(size.height)), look};
    view.rays.right[3] = Camera::kNearest;
    vkCmdPushConstants(commands, pipeline_.layout(), VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof view, &view);
    vkCmdDraw(commands, 3, 1, 0, 0);
    vkCmdEndRendering(commands);
    transition(commands, scene.image(), VK_IMAGE_ASPECT_COLOR_BIT, kColourTarget, kShaderRead);
}

} // namespace lcd
