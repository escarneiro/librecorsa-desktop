#include "render/fumes.hpp"

#include "render/scene_format.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <span>

namespace lcd {

namespace {

#include "shaders/fume.frag.h"
#include "shaders/fume.vert.h"

/// A frame's: more exhausts than any car has
constexpr std::size_t kMostFlames = 64;
constexpr std::size_t kRoom = 2 * kMostFlames + CarFumes::kMostSparks;

struct Corner {
    std::array<float, 3> at;
    /// Round a flame, and along it
    std::array<float, 2> on;
};

constexpr std::array<VkVertexInputAttributeDescription, 6> kAttributes{{
    {0, Pipeline::kVertices, VK_FORMAT_R32G32B32_SFLOAT, offsetof(Corner, at)},
    {1, Pipeline::kVertices, VK_FORMAT_R32G32_SFLOAT, offsetof(Corner, on)},
    {2, Pipeline::kInstances, VK_FORMAT_R32G32B32_SFLOAT, offsetof(SeenFume, at)},
    {3, Pipeline::kInstances, VK_FORMAT_R32G32B32_SFLOAT, offsetof(SeenFume, size)},
    {4, Pipeline::kInstances, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(SeenFume, turn)},
    {5, Pipeline::kInstances, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(SeenFume, colour)},
}};
static_assert(offsetof(SeenFume, alpha) == offsetof(SeenFume, colour) + 12);

struct Constants {
    Mat4 toPicture;
};

/// A place of nothing that burns: it doesn't fade along its length
constexpr std::array<float, 2> kEven{0.0F, -1.0F};

/// Open at its foot
void addCone(std::vector<Corner>& to, int sides) {
    const auto foot = [&](int i) {
        const double round = 2.0 * std::numbers::pi * i / sides;
        return Corner{
            {static_cast<float>(0.5 * std::sin(round)), 0.0F, static_cast<float>(0.5 * std::cos(round))},
            {static_cast<float>(i) / static_cast<float>(sides), 0.0F}};
    };
    for (int i = 0; i < sides; i++) {
        to.push_back(foot(i));
        to.push_back(foot(i + 1));
        to.push_back(
            {{0.0F, 1.0F, 0.0F}, {(static_cast<float>(i) + 0.5F) / static_cast<float>(sides), 1.0F}});
    }
}

void addBox(std::vector<Corner>& to) {
    for (std::size_t axis = 0; axis < 3; axis++)
        for (const float side : {-0.5F, 0.5F})
            for (const auto& [a, b] : {std::pair{-0.5F, -0.5F},
                                       {0.5F, -0.5F},
                                       {0.5F, 0.5F},
                                       {-0.5F, -0.5F},
                                       {0.5F, 0.5F},
                                       {-0.5F, 0.5F}}) {
                Corner c{{}, kEven};
                c.at[axis] = side;
                // Counter-clockwise from outside, on either side
                c.at[(axis + 1) % 3] = side > 0.0F ? a : b;
                c.at[(axis + 2) % 3] = side > 0.0F ? b : a;
                to.push_back(c);
            }
}

} // namespace

Fumes::Fumes(const Device& device, std::size_t framesInFlight, VkSampleCountFlagBits samples)
    : device_(device) {
    std::vector<Corner> all;
    const auto shape = [&](Shape which, const auto& add) {
        const auto first = static_cast<std::uint32_t>(all.size());
        add();
        corners_[static_cast<std::size_t>(which)] = {first, static_cast<std::uint32_t>(all.size()) - first};
    };
    shape(Shape::Flame, [&] { addCone(all, 10); });
    shape(Shape::Core, [&] { addCone(all, 8); });
    shape(Shape::Spark, [&] { addBox(all); });
    const auto room = [&](std::size_t bytes) {
        return std::make_unique<Buffer>(device, bytes, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
                                        Buffer::Memory::Shared);
    };
    shapes_ = room(all.size() * sizeof(Corner));
    shapes_->write(std::as_bytes(std::span(all)));
    for (std::size_t i = 0; i < framesInFlight; i++)
        frames_.push_back(room(kRoom * sizeof(SeenFume)));
    make(mirror_, VK_SAMPLE_COUNT_1_BIT);
    setSamples(samples);
}

void Fumes::setSamples(VkSampleCountFlagBits samples) {
    make(scene_, samples);
}

void Fumes::make(std::optional<Pipeline>& pipeline, VkSampleCountFlagBits samples) const {
    PipelineOptions options;
    options.vertex = fume_vert;
    options.fragment = fume_frag;
    options.colourFormat = kSceneFormat;
    options.samples = samples;
    options.vertexBytes = sizeof(Corner);
    options.instanceBytes = sizeof(SeenFume);
    options.vertexAttributes = kAttributes;
    options.depthTest = true;
    options.blend = PipelineOptions::Blend::Add;
    options.pushConstantBytes = sizeof(Constants);
    pipeline.emplace(device_, options);
}

void Fumes::prepare(std::size_t frame, const CarFumes* fumes, const Mat4& body) {
    frame_ = frame;
    seen_ = {};
    body_ = body;
    if (fumes == nullptr)
        return;
    std::vector<SeenFume> all;
    const auto put = [&](Shape which, const std::vector<SeenFume>& some, std::size_t most) {
        const std::size_t count = std::min(some.size(), most);
        seen_[static_cast<std::size_t>(which)] = {static_cast<std::uint32_t>(all.size()),
                                                  static_cast<std::uint32_t>(count)};
        all.insert(all.end(), some.begin(), some.begin() + static_cast<std::ptrdiff_t>(count));
    };
    put(Shape::Flame, fumes->flames(), kMostFlames);
    put(Shape::Core, fumes->cores(), kMostFlames);
    put(Shape::Spark, fumes->sparks(), CarFumes::kMostSparks);
    if (!all.empty())
        frames_[frame]->write(std::as_bytes(std::span(all)));
}

void Fumes::draw(VkCommandBuffer commands, bool mirror, const Camera& camera, float aspect) const {
    if (std::ranges::all_of(seen_, [](const Range& some) { return some.count == 0; }))
        return;
    const Pipeline& pipeline = mirror ? *mirror_ : *scene_;
    pipeline.bind(commands);
    const Constants constants{multiply(camera.viewProjection(aspect), body_)};
    vkCmdPushConstants(commands, pipeline.layout(), VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof constants,
                       &constants);
    const std::array buffers{shapes_->handle(), frames_[frame_]->handle()};
    constexpr std::array<VkDeviceSize, 2> starts{};
    vkCmdBindVertexBuffers(commands, Pipeline::kVertices, 2, buffers.data(), starts.data());
    vkCmdSetFrontFace(commands, VK_FRONT_FACE_COUNTER_CLOCKWISE);
    for (std::size_t i = 0; i < kShapes; i++) {
        if (seen_[i].count == 0)
            continue;
        // A flame is seen from the inside too
        const bool flame =
            i == static_cast<std::size_t>(Shape::Flame) || i == static_cast<std::size_t>(Shape::Core);
        vkCmdSetCullMode(commands, flame ? VK_CULL_MODE_NONE : VK_CULL_MODE_BACK_BIT);
        vkCmdDraw(commands, corners_[i].count, seen_[i].count, corners_[i].first, seen_[i].first);
    }
}

} // namespace lcd
