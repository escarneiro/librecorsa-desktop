#include "render/crowd_view.hpp"

#include "render/scene_format.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <span>

namespace lcd {

namespace {

#include "shaders/crowd.frag.h"
#include "shaders/crowd.vert.h"

/// crowd.vert's
constexpr std::size_t kCars = 6;
struct CrowdConstants {
    std::array<std::array<float, 4>, kCars> cars;
    std::array<float, 4> now;
};

constexpr VkFormat kThree = VK_FORMAT_R32G32B32_SFLOAT;
constexpr VkFormat kFour = VK_FORMAT_R32G32B32A32_SFLOAT;
constexpr std::array<VkVertexInputAttributeDescription, 6> kAttributes{{
    {0, Pipeline::kVertices, kThree, offsetof(FigureCorner, at)},
    {1, Pipeline::kVertices, kThree, offsetof(FigureCorner, normal)},
    {2, Pipeline::kVertices, VK_FORMAT_R32G32_SFLOAT, offsetof(FigureCorner, rig)},
    {3, Pipeline::kInstances, kFour, offsetof(SeenSpectator, stands)},
    {4, Pipeline::kInstances, kFour, offsetof(SeenSpectator, look)},
    {5, Pipeline::kInstances, kFour, offsetof(SeenSpectator, dress)},
}};

template <typename Item>
std::unique_ptr<Buffer> filled(const Device& device, const std::vector<Item>& items, VkBufferUsageFlags use) {
    const std::span<const std::byte> bytes = std::as_bytes(std::span(items));
    auto out = std::make_unique<Buffer>(device, bytes.size(), use, Buffer::Memory::Shared);
    out->write(bytes);
    return out;
}

} // namespace

CrowdView::CrowdView(const Device& device, const Crowd& crowd, std::size_t framesInFlight,
                     VkSampleCountFlagBits samples, VkDescriptorSetLayout frameLayout)
    : device_(device), pick_(crowd),
      descriptors_(device, static_cast<std::uint32_t>(framesInFlight),
                   std::array{VkDescriptorPoolSize{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,
                                                   static_cast<std::uint32_t>(framesInFlight)}}) {
    const Figure figure = crowdFigure();
    corners_ = filled(device, figure.corners, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);
    indices_ = filled(device, figure.indices, VK_BUFFER_USAGE_INDEX_BUFFER_BIT);
    indexCount_ = static_cast<std::uint32_t>(figure.indices.size());
    constexpr VkDescriptorType uniform = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
    layout_ = descriptors_.layout(
        std::array{VkDescriptorSetLayoutBinding{0, uniform, 1, VK_SHADER_STAGE_VERTEX_BIT, nullptr}});
    const std::size_t most = std::clamp<std::size_t>(pick_.size(), 1, CrowdPick::kMost);
    for (std::size_t i = 0; i < framesInFlight; i++) {
        Frame& frame = frames_.emplace_back();
        frame.constants = std::make_unique<Buffer>(
            device, sizeof(CrowdConstants), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, Buffer::Memory::Shared);
        frame.people = std::make_unique<Buffer>(device, most * sizeof(SeenSpectator),
                                                VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, Buffer::Memory::Shared);
        frame.set = descriptors_.allocate(layout_);
        descriptors_.write(frame.set, 0, uniform,
                           VkDescriptorBufferInfo{frame.constants->handle(), 0, sizeof(CrowdConstants)});
    }
    setSamples(samples, frameLayout);
}

void CrowdView::setSamples(VkSampleCountFlagBits samples, VkDescriptorSetLayout frameLayout) {
    const std::array layouts{frameLayout, layout_};
    PipelineOptions options;
    options.vertex = crowd_vert;
    options.fragment = crowd_frag;
    options.colourFormat = kSceneFormat;
    options.samples = samples;
    options.vertexBytes = sizeof(FigureCorner);
    options.instanceBytes = sizeof(SeenSpectator);
    options.vertexAttributes = kAttributes;
    options.depthTest = options.depthWrite = true;
    options.descriptors = layouts;
    pipeline_.emplace(device_, options);
}

void CrowdView::prepare(std::size_t frame, const Shown& shown, const Camera& camera) {
    frame_ = frame;
    shown_ = 0;
    if (pick_.empty())
        return;
    clock_ += shown.seconds;
    const Vector3 eye{double{camera.position[0]}, double{camera.position[1]}, double{camera.position[2]}};
    const Vec3& back = camera.axes.back;
    if (pick_.update(clock_ * 1000.0, eye, {-double{back[0]}, -double{back[1]}, -double{back[2]}},
                     shown.detail, shown.flashes > 0.0))
        picks_++;
    const std::span<const SeenSpectator> seen = pick_.seen();
    shown_ = static_cast<std::uint32_t>(seen.size());
    if (seen.empty())
        return;
    Frame& to = frames_[frame];
    if (to.holds != picks_)
        to.people->write(std::as_bytes(seen));
    to.holds = picks_;
    // The others come with the races
    CrowdConstants constants{};
    for (std::size_t axis = 0; axis < 3; axis++)
        constants.cars[0][axis] = static_cast<float>(shown.car[axis]);
    constants.cars[0][3] = 1.0F;
    constants.now = {static_cast<float>(std::fmod(clock_, 3600.0)), static_cast<float>(shown.flashes), 0.0F,
                     0.0F};
    to.constants->write(std::as_bytes(std::span(&constants, 1)));
}

void CrowdView::draw(VkCommandBuffer commands, VkDescriptorSet scene) const {
    if (shown_ == 0)
        return;
    pipeline_->bind(commands);
    const std::array sets{scene, frames_[frame_].set};
    vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline_->layout(), 0,
                            static_cast<std::uint32_t>(sets.size()), sets.data(), 0, nullptr);
    const std::array buffers{corners_->handle(), frames_[frame_].people->handle()};
    constexpr std::array<VkDeviceSize, 2> starts{};
    vkCmdBindVertexBuffers(commands, Pipeline::kVertices, 2, buffers.data(), starts.data());
    vkCmdBindIndexBuffer(commands, indices_->handle(), 0, VK_INDEX_TYPE_UINT16);
    vkCmdSetCullMode(commands, VK_CULL_MODE_BACK_BIT);
    vkCmdSetFrontFace(commands, VK_FRONT_FACE_COUNTER_CLOCKWISE);
    vkCmdDrawIndexed(commands, indexCount_, shown_, 0, 0, 0);
}

} // namespace lcd
