#include "render/particles.hpp"

#include "core/jsmath.hpp"
#include "render/scene_format.hpp"

#include <algorithm>
#include <cstddef>
#include <span>

namespace lcd {

namespace {

#include "shaders/chunk.frag.h"
#include "shaders/chunk.vert.h"
#include "shaders/ground_mark.frag.h"
#include "shaders/ground_mark.vert.h"
#include "shaders/puff.frag.h"
#include "shaders/puff.vert.h"

/// The most of each that a frame can have
constexpr std::size_t kMostPuffs = 360 + CarFumes::kMostPuffs;
constexpr std::size_t kMostChunks = 256;
/// The web draws exhaust smoke as plain balls. So much thicker is a soft puff, to hide as much
constexpr float kSofter = 1.5F;
/// So much nearer are the marks than the ground under them (as in the web, by its slope alone)
constexpr float kNearer = 2.0F;

constexpr VkFormat kThree = VK_FORMAT_R32G32B32_SFLOAT;
constexpr VkFormat kFour = VK_FORMAT_R32G32B32A32_SFLOAT;
constexpr std::uint32_t kOnce = Pipeline::kInstances;

constexpr std::array<VkVertexInputAttributeDescription, 3> kPuff{{
    // Its place and its size are side by side, as are its colour and its alpha
    {0, kOnce, kFour, offsetof(SeenPuff, at)},
    {1, kOnce, kFour, offsetof(SeenPuff, colour)},
    {2, kOnce, VK_FORMAT_R32_SFLOAT, offsetof(SeenPuff, turn)},
}};
static_assert(offsetof(SeenPuff, size) == offsetof(SeenPuff, at) + 12);
static_assert(offsetof(SeenPuff, alpha) == offsetof(SeenPuff, colour) + 12);

constexpr std::array<VkVertexInputAttributeDescription, 6> kChunk{{
    {0, Pipeline::kVertices, kThree, offsetof(RockCorner, at)},
    {1, Pipeline::kVertices, kThree, offsetof(RockCorner, normal)},
    {2, kOnce, kThree, offsetof(SeenChunk, at)},
    {3, kOnce, kThree, offsetof(SeenChunk, size)},
    {4, kOnce, kFour, offsetof(SeenChunk, turn)},
    {5, kOnce, kThree, offsetof(SeenChunk, colour)},
}};

constexpr std::array<VkVertexInputAttributeDescription, 5> kMark{{
    {0, kOnce, kThree, offsetof(GroundMark, corners)},
    {1, kOnce, kThree, offsetof(GroundMark, corners) + 12},
    {2, kOnce, kThree, offsetof(GroundMark, corners) + 24},
    {3, kOnce, kThree, offsetof(GroundMark, corners) + 36},
    {4, kOnce, kFour, offsetof(GroundMark, colour)},
}};
static_assert(offsetof(GroundMark, alpha) == offsetof(GroundMark, colour) + 12);

struct PuffConstants {
    Mat4 toPicture;
    std::array<float, 4> right;
    std::array<float, 4> up;
};
struct ChunkConstants {
    Mat4 toPicture;
    std::array<float, 4> toSun;
    std::array<float, 4> sun;
    std::array<float, 4> fromAbove;
    std::array<float, 4> fromBelow;
};
struct MarkConstants {
    Mat4 toPicture;
    float light;
};

template <typename Constants>
void push(VkCommandBuffer commands, const Pipeline& pipeline, const Constants& constants) {
    vkCmdPushConstants(commands, pipeline.layout(), VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof constants,
                       &constants);
}

void bindInstances(VkCommandBuffer commands, const Buffer& buffer) {
    const VkBuffer handle = buffer.handle();
    constexpr VkDeviceSize start = 0;
    vkCmdBindVertexBuffers(commands, Pipeline::kInstances, 1, &handle, &start);
}

/// @returns how many went in
template <typename Item> std::uint32_t fill(Buffer& buffer, std::span<const Item> items) {
    const std::span<const Item> some = items.first(std::min(items.size(), buffer.size() / sizeof(Item)));
    if (!some.empty())
        buffer.write(std::as_bytes(some));
    return static_cast<std::uint32_t>(some.size());
}

} // namespace

namespace {

/// The web's light level: 0 by night, 1 with the sun 14 degrees up
double dayLevel(const SkyMoment& moment) {
    return clamp((moment.elevation + 3.0) / 17.0, 0.0, 1.0) * (1.0 - 0.4 * moment.cloud);
}

} // namespace

float smokeLight(const SkyMoment& moment) {
    return static_cast<float>(clamp(0.3 + 0.7 * dayLevel(moment), 0.25, 1.0));
}

float markLight(const SkyMoment& moment) {
    return static_cast<float>(0.03 + 0.97 * dayLevel(moment));
}

Particles::Particles(const Device& device, std::size_t framesInFlight, VkSampleCountFlagBits samples)
    : device_(device), rock_(device, rockCorners().size() * sizeof(RockCorner),
                             VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, Buffer::Memory::Shared) {
    const std::vector<RockCorner> rock = rockCorners();
    rock_.write(std::as_bytes(std::span(rock)));
    rockCorners_ = static_cast<std::uint32_t>(rock.size());
    const auto room = [&](std::size_t bytes) {
        return std::make_unique<Buffer>(device, bytes, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
                                        Buffer::Memory::Shared);
    };
    for (std::size_t i = 0; i < framesInFlight; i++)
        frames_.push_back({room(kMostChunks * sizeof(SeenChunk)),
                           room(CarParticles::kMostMarks * sizeof(GroundMark)),
                           room(kMostPuffs * sizeof(SeenPuff))});
    make(mirror_, VK_SAMPLE_COUNT_1_BIT);
    setSamples(samples);
}

void Particles::setSamples(VkSampleCountFlagBits samples) {
    make(scene_, samples);
}

void Particles::make(Pipelines& pipelines, VkSampleCountFlagBits samples) const {
    PipelineOptions chunks;
    chunks.vertex = chunk_vert;
    chunks.fragment = chunk_frag;
    chunks.colourFormat = kSceneFormat;
    chunks.samples = samples;
    chunks.vertexBytes = sizeof(RockCorner);
    chunks.instanceBytes = sizeof(SeenChunk);
    chunks.vertexAttributes = kChunk;
    chunks.depthTest = chunks.depthWrite = true;
    chunks.pushConstantBytes = sizeof(ChunkConstants);
    pipelines.chunks.emplace(device_, chunks);

    PipelineOptions marks;
    marks.vertex = ground_mark_vert;
    marks.fragment = ground_mark_frag;
    marks.colourFormat = kSceneFormat;
    marks.samples = samples;
    marks.strip = true;
    marks.instanceBytes = sizeof(GroundMark);
    marks.vertexAttributes = kMark;
    marks.depthTest = marks.depthSetWhileDrawing = true;
    marks.blend = PipelineOptions::Blend::Over;
    marks.pushConstantBytes = sizeof(MarkConstants);
    pipelines.marks.emplace(device_, marks);

    PipelineOptions puffs;
    puffs.vertex = puff_vert;
    puffs.fragment = puff_frag;
    puffs.colourFormat = kSceneFormat;
    puffs.samples = samples;
    puffs.strip = true;
    puffs.instanceBytes = sizeof(SeenPuff);
    puffs.vertexAttributes = kPuff;
    puffs.depthTest = true;
    puffs.blend = PipelineOptions::Blend::Over;
    puffs.pushConstantBytes = sizeof(PuffConstants);
    pipelines.puffs.emplace(device_, puffs);
}

void Particles::prepare(std::size_t frame, const CarParticles* particles, const CarFumes* fumes,
                        const Mat4& body) {
    frame_ = frame;
    chunks_ = marks_ = puffs_ = 0;
    const Frame& to = frames_[frame];
    std::vector<SeenPuff> puffs;
    if (particles != nullptr) {
        chunks_ = fill(*to.chunks, particles->chunks());
        marks_ = fill(*to.marks, particles->marks());
        puffs.assign(particles->puffs().begin(), particles->puffs().end());
    }
    if (fumes != nullptr) {
        for (SeenPuff puff : fumes->puffs()) {
            const std::array<float, 3> at = puff.at;
            for (std::size_t row = 0; row < 3; row++)
                puff.at[row] =
                    body[row] * at[0] + body[4 + row] * at[1] + body[8 + row] * at[2] + body[12 + row];
            puff.alpha *= kSofter;
            puffs.push_back(puff);
        }
    }
    puffs_ = fill<SeenPuff>(*to.puffs, puffs);
}

void Particles::drawChunks(VkCommandBuffer commands, Into into, const View& view) const {
    if (chunks_ == 0)
        return;
    const Pipeline& pipeline = *pipelines(into).chunks;
    pipeline.bind(commands);
    push(commands, pipeline,
         ChunkConstants{view.camera.viewProjection(view.aspect), view.daylight.toSun, view.daylight.sun,
                        view.daylight.fromAbove, view.daylight.fromBelow});
    const VkBuffer rock = rock_.handle();
    constexpr VkDeviceSize start = 0;
    vkCmdBindVertexBuffers(commands, Pipeline::kVertices, 1, &rock, &start);
    bindInstances(commands, *frames_[frame_].chunks);
    vkCmdSetCullMode(commands, VK_CULL_MODE_NONE);
    vkCmdSetFrontFace(commands, VK_FRONT_FACE_COUNTER_CLOCKWISE);
    vkCmdDraw(commands, rockCorners_, chunks_, 0, 0);
}

void Particles::drawMarks(VkCommandBuffer commands, Into into, const View& view) const {
    if (marks_ == 0)
        return;
    const Pipeline& pipeline = *pipelines(into).marks;
    pipeline.bind(commands);
    push(commands, pipeline, MarkConstants{view.camera.viewProjection(view.aspect), markLight(view.moment)});
    bindInstances(commands, *frames_[frame_].marks);
    // Depth is reversed (1 near): towards the eye is up
    vkCmdSetDepthBiasEnable(commands, VK_TRUE);
    vkCmdSetDepthBias(commands, 0.0F, 0.0F, kNearer);
    vkCmdSetDepthWriteEnable(commands, VK_FALSE);
    vkCmdDraw(commands, 4, marks_, 0, 0);
}

void Particles::drawPuffs(VkCommandBuffer commands, Into into, const View& view) const {
    if (puffs_ == 0)
        return;
    const Pipeline& pipeline = *pipelines(into).puffs;
    pipeline.bind(commands);
    const Vec3& right = view.camera.axes.right;
    const Vec3& up = view.camera.axes.up;
    push(commands, pipeline,
         PuffConstants{view.camera.viewProjection(view.aspect),
                       {right[0], right[1], right[2], smokeLight(view.moment)},
                       {up[0], up[1], up[2], 0.0F}});
    bindInstances(commands, *frames_[frame_].puffs);
    vkCmdDraw(commands, 4, puffs_, 0, 0);
}

} // namespace lcd
