#include "render/racing_line.hpp"

#include "render/scene_format.hpp"

#include <algorithm>

namespace lcd {

namespace {

#include "shaders/racing_line.frag.h"
#include "shaders/racing_line.vert.h"

struct Constants {
    Mat4 toPicture;
    std::array<float, 4> haze;
    float opacity;
};

// So much nearer than the road under them
constexpr float kLineNearer = 3.0F;
constexpr float kPitsNearer = 4.0F;
constexpr float kEdgesNearer = 2.0F;

constexpr std::uint32_t kOnce = Pipeline::kInstances;
constexpr VkFormat kThree = VK_FORMAT_R32G32B32_SFLOAT;
constexpr std::array<VkVertexInputAttributeDescription, 5> kPiece{{
    {0, kOnce, kThree, offsetof(LinePiece, corners)},
    {1, kOnce, kThree, offsetof(LinePiece, corners) + 12},
    {2, kOnce, kThree, offsetof(LinePiece, corners) + 24},
    {3, kOnce, kThree, offsetof(LinePiece, corners) + 36},
    {4, kOnce, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(LinePiece, colour)},
}};

} // namespace

RacingLineView::RacingLineView(const Device& device, std::size_t framesInFlight,
                               VkSampleCountFlagBits samples)
    : device_(device), frames_(framesInFlight) {
    setSamples(samples);
}

void RacingLineView::setSamples(VkSampleCountFlagBits samples) {
    PipelineOptions options;
    options.vertex = racing_line_vert;
    options.fragment = racing_line_frag;
    options.colourFormat = kSceneFormat;
    options.samples = samples;
    options.strip = true;
    options.instanceBytes = sizeof(LinePiece);
    options.vertexAttributes = kPiece;
    options.depthTest = options.depthSetWhileDrawing = true;
    options.pushConstantBytes = sizeof(Constants);
    options.blend = PipelineOptions::Blend::Over;
    over_.emplace(device_, options);
    options.blend = PipelineOptions::Blend::Add;
    added_.emplace(device_, options);
}

void RacingLineView::prepare(std::size_t frame, std::span<const LinePiece> line,
                             std::span<const LinePiece> pits, std::span<const LinePiece> edges) {
    frame_ = frame;
    line_ = static_cast<std::uint32_t>(line.size());
    pits_ = static_cast<std::uint32_t>(pits.size());
    edges_ = static_cast<std::uint32_t>(edges.size());
    const std::size_t count = shown();
    if (count == 0)
        return;
    Frame& to = frames_[frame];
    if (to.room < count) {
        to.room = std::max(count, 2 * to.room);
        to.pieces = std::make_unique<Buffer>(device_, to.room * sizeof(LinePiece),
                                             VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, Buffer::Memory::Shared);
    }
    if (!line.empty())
        to.pieces->write(std::as_bytes(line));
    if (!pits.empty())
        to.pieces->write(std::as_bytes(pits), line.size_bytes());
    if (!edges.empty())
        to.pieces->write(std::as_bytes(edges), line.size_bytes() + pits.size_bytes());
}

void RacingLineView::draw(VkCommandBuffer commands, const Camera& camera, float aspect, float opacity,
                          const std::array<float, 4>& haze) const {
    if (shown() == 0)
        return;
    const VkBuffer pieces = frames_[frame_].pieces->handle();
    constexpr VkDeviceSize start = 0;
    vkCmdBindVertexBuffers(commands, Pipeline::kInstances, 1, &pieces, &start);
    Constants constants{camera.viewProjection(aspect), haze, 1.0F};
    const auto lay = [&](const Pipeline& pipeline, float nearer, float share, std::uint32_t count,
                         std::uint32_t first) {
        if (count == 0)
            return;
        constants.opacity = share;
        pipeline.bind(commands);
        vkCmdPushConstants(commands, pipeline.layout(), VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(constants),
                           &constants);
        // Depth is reversed (1 near): towards the eye is up
        vkCmdSetDepthBiasEnable(commands, VK_TRUE);
        vkCmdSetDepthBias(commands, nearer, 0.0F, nearer);
        vkCmdSetDepthWriteEnable(commands, VK_FALSE);
        vkCmdDraw(commands, 4, count, 0, first);
    };
    lay(*over_, kLineNearer, opacity, line_, 0);
    lay(*over_, kPitsNearer, 1.0F, pits_, line_);
    lay(*added_, kEdgesNearer, 1.0F, edges_, line_ + pits_);
}

} // namespace lcd
