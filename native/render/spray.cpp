#include "render/spray.hpp"

#include "render/scene_format.hpp"

#include <algorithm>
#include <array>

namespace lcd {

namespace {

#include "shaders/spray.frag.h"
#include "shaders/spray.vert.h"

/// The most of any quality
constexpr std::size_t kMostPuffs = TyreSpray::Amount{}.puffs;

constexpr VkFormat kFour = VK_FORMAT_R32G32B32A32_SFLOAT;
constexpr std::array<VkVertexInputAttributeDescription, 2> kPuff{{
    {0, Pipeline::kInstances, kFour, offsetof(SeenSpray, at)},
    {1, Pipeline::kInstances, kFour, offsetof(SeenSpray, alpha)},
}};
static_assert(offsetof(SeenSpray, size) == offsetof(SeenSpray, at) + 12);
static_assert(offsetof(SeenSpray, glow) == offsetof(SeenSpray, alpha) + 12);

constexpr VkDescriptorType kUniform = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
constexpr VkDescriptorType kPicture = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;

Image wispPicture() {
    Image out;
    out.width = out.height = kWisps;
    for (const std::uint8_t wisp : sprayWisps())
        out.pixels.insert(out.pixels.end(), {wisp, wisp, wisp, 255});
    return out;
}

} // namespace

Spray::Spray(const Device& device, std::size_t framesInFlight, VkSampleCountFlagBits samples)
    : device_(device),
      descriptors_(device, static_cast<std::uint32_t>(framesInFlight),
                   std::array{VkDescriptorPoolSize{kUniform, static_cast<std::uint32_t>(framesInFlight)},
                              VkDescriptorPoolSize{kPicture, static_cast<std::uint32_t>(framesInFlight)}}) {
    Upload upload(device);
    Texture smooth;
    smooth.mipmaps = false;
    wisps_ = std::make_unique<TextureImage>(device, upload, wispPicture(), smooth, TextureImage::Holds::Data);
    upload.finish();
    setLayout_ = descriptors_.layout(
        std::array{VkDescriptorSetLayoutBinding{
                       0, kUniform, 1, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
                   VkDescriptorSetLayoutBinding{1, kPicture, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}});
    for (std::size_t i = 0; i < framesInFlight; i++) {
        Frame& frame = frames_.emplace_back();
        frame.constants = std::make_unique<Buffer>(
            device, sizeof(SprayFrame), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, Buffer::Memory::Shared);
        frame.puffs = std::make_unique<Buffer>(device, kMostPuffs * sizeof(SeenSpray),
                                               VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, Buffer::Memory::Shared);
        frame.set = descriptors_.allocate(setLayout_);
        descriptors_.write(frame.set, 0, kUniform,
                           VkDescriptorBufferInfo{frame.constants->handle(), 0, sizeof(SprayFrame)});
        descriptors_.write(frame.set, 1, kPicture, wisps_->descriptor());
    }
    setSamples(samples);
}

void Spray::setSamples(VkSampleCountFlagBits samples) {
    PipelineOptions options;
    options.vertex = spray_vert;
    options.fragment = spray_frag;
    options.colourFormat = kSceneFormat;
    options.samples = samples;
    options.strip = true;
    options.instanceBytes = sizeof(SeenSpray);
    options.vertexAttributes = kPuff;
    options.depthTest = true;
    options.blend = PipelineOptions::Blend::Over;
    options.descriptors = std::span(&setLayout_, 1);
    pipeline_.emplace(device_, options);
}

void Spray::prepare(std::size_t frame, std::span<const SeenSpray> puffs, const SprayFrame& look) {
    frame_ = frame;
    puffs = puffs.first(std::min(puffs.size(), kMostPuffs));
    puffs_ = static_cast<std::uint32_t>(puffs.size());
    if (puffs_ == 0)
        return;
    frames_[frame].puffs->write(std::as_bytes(puffs));
    frames_[frame].constants->write(std::as_bytes(std::span(&look, 1)));
}

void Spray::draw(VkCommandBuffer commands) const {
    if (puffs_ == 0)
        return;
    const Frame& frame = frames_[frame_];
    pipeline_->bind(commands);
    vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline_->layout(), 0, 1, &frame.set,
                            0, nullptr);
    const VkBuffer puffs = frame.puffs->handle();
    constexpr VkDeviceSize start = 0;
    vkCmdBindVertexBuffers(commands, Pipeline::kInstances, 1, &puffs, &start);
    // It faces the camera whichever way round its corners go
    vkCmdSetCullMode(commands, VK_CULL_MODE_NONE);
    vkCmdSetFrontFace(commands, VK_FRONT_FACE_COUNTER_CLOCKWISE);
    vkCmdDraw(commands, 4, puffs_, 0, 0);
}

} // namespace lcd
