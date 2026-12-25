#include "render/falling_rain.hpp"

#include "render/scene_format.hpp"

#include <algorithm>
#include <array>
#include <random>
#include <span>

namespace lcd {

namespace {

#include "shaders/beam_cone.frag.h"
#include "shaders/beam_cone.vert.h"
#include "shaders/rain.frag.h"
#include "shaders/rain.vert.h"

using Seed = std::array<float, 4>;
/// Two for each of the cars that a circuit's rain is lit by
constexpr std::size_t kMostCones = 2 * kMostRainBeams;
/// beam_cone.vert's SIDES, RINGS and corners of a square
constexpr std::uint32_t kConeCorners = 20 * 6 * 6;

constexpr VkFormat kFour = VK_FORMAT_R32G32B32A32_SFLOAT;
constexpr std::array<VkVertexInputAttributeDescription, 1> kSeed{{{0, Pipeline::kInstances, kFour, 0}}};
constexpr std::array<VkVertexInputAttributeDescription, 5> kCone{{
    {0, Pipeline::kInstances, kFour, offsetof(BeamCone, toWorld)},
    {1, Pipeline::kInstances, kFour, offsetof(BeamCone, toWorld) + 16},
    {2, Pipeline::kInstances, kFour, offsetof(BeamCone, toWorld) + 32},
    {3, Pipeline::kInstances, kFour, offsetof(BeamCone, toWorld) + 48},
    {4, Pipeline::kInstances, VK_FORMAT_R32G32_SFLOAT, offsetof(BeamCone, strength)},
}};
static_assert(offsetof(BeamCone, road) == offsetof(BeamCone, strength) + 4);

struct ConeConstants {
    Mat4 toPicture;
    std::array<float, 4> eye;
};

std::vector<Seed> seeds() {
    // Always the same rain, so that pictures can be compared
    std::minstd_rand random(20261224);
    std::uniform_real_distribution<float> any(0.0F, 1.0F);
    std::vector<Seed> out(kMostStreaks);
    for (std::size_t i = 0; i < out.size(); i++) {
        for (std::size_t axis = 0; axis < 3; axis++)
            out[i][axis] = any(random);
        // Three in ten are far ones, however many are drawn
        out[i][3] = i % 10 >= 7 ? 1.0F : 0.0F;
    }
    return out;
}

constexpr VkDescriptorPoolSize poolFor(std::size_t frames) {
    return {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, static_cast<std::uint32_t>(frames)};
}

} // namespace

FallingRain::FallingRain(const Device& device, std::size_t framesInFlight, VkSampleCountFlagBits samples)
    : device_(device),
      descriptors_(device, static_cast<std::uint32_t>(framesInFlight), std::array{poolFor(framesInFlight)}),
      seeds_(device, kMostStreaks * sizeof(Seed), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, Buffer::Memory::Shared) {
    const std::vector<Seed> all = seeds();
    seeds_.write(std::as_bytes(std::span(all)));
    constexpr VkDescriptorType uniform = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
    setLayout_ = descriptors_.layout(
        std::array{VkDescriptorSetLayoutBinding{0, uniform, 1, VK_SHADER_STAGE_VERTEX_BIT, nullptr}});
    for (std::size_t i = 0; i < framesInFlight; i++) {
        Frame& frame = frames_.emplace_back();
        frame.constants = std::make_unique<Buffer>(
            device, sizeof(RainFrame), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, Buffer::Memory::Shared);
        frame.cones = std::make_unique<Buffer>(device, kMostCones * sizeof(BeamCone),
                                               VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, Buffer::Memory::Shared);
        frame.set = descriptors_.allocate(setLayout_);
        descriptors_.write(frame.set, 0, uniform,
                           VkDescriptorBufferInfo{frame.constants->handle(), 0, sizeof(RainFrame)});
    }
    setSamples(samples);
}

void FallingRain::setSamples(VkSampleCountFlagBits samples) {
    PipelineOptions streaks;
    streaks.vertex = rain_vert;
    streaks.fragment = rain_frag;
    streaks.colourFormat = kSceneFormat;
    streaks.samples = samples;
    streaks.strip = true;
    streaks.instanceBytes = sizeof(Seed);
    streaks.vertexAttributes = kSeed;
    streaks.depthTest = true;
    streaks.blend = PipelineOptions::Blend::Over;
    streaks.descriptors = std::span(&setLayout_, 1);
    streaksDrawn_.emplace(device_, streaks);

    PipelineOptions cones;
    cones.vertex = beam_cone_vert;
    cones.fragment = beam_cone_frag;
    cones.colourFormat = kSceneFormat;
    cones.samples = samples;
    cones.instanceBytes = sizeof(BeamCone);
    cones.vertexAttributes = kCone;
    cones.depthTest = true;
    cones.blend = PipelineOptions::Blend::Add;
    cones.pushConstantBytes = sizeof(ConeConstants);
    conesDrawn_.emplace(device_, cones);
}

void FallingRain::prepare(std::size_t frame, double seconds, const Shown& shown, const Camera& camera,
                          VkExtent2D size) {
    frame_ = frame;
    streaks_ = streaksIn(shown.scene.rain, shown.most);
    const float aspect = static_cast<float>(size.width) / static_cast<float>(size.height);
    const RainFrame now = look_.frame(seconds, shown.scene, camera, aspect, size.height);
    if (streaks_ > 0)
        frames_[frame].constants->write(std::as_bytes(std::span(&now, 1)));
    std::vector<BeamCone> cones =
        beamCones(shown.scene.beams, shown.scene.rain, shown.scene.day, shown.beamCars);
    cones.resize(std::min(cones.size(), kMostCones));
    cones_ = static_cast<std::uint32_t>(cones.size());
    if (cones_ > 0)
        frames_[frame].cones->write(std::as_bytes(std::span(cones)));
}

void FallingRain::drawBeams(VkCommandBuffer commands, const Camera& camera, float aspect, float haze) const {
    if (cones_ == 0)
        return;
    conesDrawn_->bind(commands);
    const ConeConstants constants{camera.viewProjection(aspect),
                                  {camera.position[0], camera.position[1], camera.position[2], haze}};
    vkCmdPushConstants(commands, conesDrawn_->layout(), VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof constants,
                       &constants);
    const VkBuffer cones = frames_[frame_].cones->handle();
    constexpr VkDeviceSize start = 0;
    vkCmdBindVertexBuffers(commands, Pipeline::kInstances, 1, &cones, &start);
    vkCmdSetCullMode(commands, VK_CULL_MODE_NONE);
    vkCmdSetFrontFace(commands, VK_FRONT_FACE_COUNTER_CLOCKWISE);
    vkCmdDraw(commands, kConeCorners, cones_, 0, 0);
}

void FallingRain::drawStreaks(VkCommandBuffer commands) const {
    if (streaks_ == 0)
        return;
    streaksDrawn_->bind(commands);
    vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, streaksDrawn_->layout(), 0, 1,
                            &frames_[frame_].set, 0, nullptr);
    const VkBuffer seeds = seeds_.handle();
    constexpr VkDeviceSize start = 0;
    vkCmdBindVertexBuffers(commands, Pipeline::kInstances, 1, &seeds, &start);
    // It faces the camera whichever way round its corners go
    vkCmdSetCullMode(commands, VK_CULL_MODE_NONE);
    vkCmdSetFrontFace(commands, VK_FRONT_FACE_COUNTER_CLOCKWISE);
    vkCmdDraw(commands, 4, streaks_, 0, 0);
}

} // namespace lcd
