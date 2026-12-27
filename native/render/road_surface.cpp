#include "render/road_surface.hpp"

#include "core/jsmath.hpp"
#include "core/chance.hpp"
#include "render/barrier.hpp"
#include "render/rendering.hpp"

#include <cstddef>
#include <span>

namespace lcd {

namespace {

#include "shaders/picture.vert.h"
#include "shaders/road_fade.frag.h"
#include "shaders/road_marks.frag.h"
#include "shaders/road_marks.vert.h"

constexpr VkFormat kFormat = VK_FORMAT_R8G8B8A8_UNORM;

constexpr std::array<VkVertexInputAttributeDescription, 2> kAttributes{{
    {0, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(RoadMarks::Vertex, at)},
    {1, 0, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(RoadMarks::Vertex, adds)},
}};

Texture settings(bool smooth) {
    Texture out;
    out.wrapU = out.wrapV = Wrap::Clamp;
    out.smooth = out.mipmaps = smooth;
    return out;
}

} // namespace

RoadSurface::RoadSurface(const Device& device, const RoadPlan& plan, std::size_t framesInFlight)
    : rubberPlace_{static_cast<float>(plan.rubber.x), static_cast<float>(plan.rubber.z),
                   static_cast<float>(1.0 / plan.rubber.side), 0.0F},
      smooth_(device),
      marks_(device, kFormat, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
             VK_IMAGE_ASPECT_COLOR_BIT) {
    const Image nothing{1, 1, {0, 0, 0, 0}};
    Upload upload(device);
    rubber_.emplace(device, upload, plan.rubber.picture.pixels.empty() ? nothing : plan.rubber.picture,
                    settings(true), TextureImage::Holds::Data);
    index_.emplace(device, upload, plan.tiles ? plan.tiles->index() : nothing, settings(false),
                   TextureImage::Holds::Data);
    upload.finish();
    marks_.resize(plan.tiles ? VkExtent2D{static_cast<std::uint32_t>(plan.tiles->width),
                                          static_cast<std::uint32_t>(plan.tiles->height)}
                             : VkExtent2D{1, 1});
    if (!plan.tiles)
        return;
    laid_.emplace(*plan.tiles, chance());
    for (std::size_t i = 0; i < framesInFlight; i++)
        vertices_.push_back(
            std::make_unique<Buffer>(device, RoadMarks::kMostVertices * sizeof(RoadMarks::Vertex),
                                     VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, Buffer::Memory::Shared));
    PipelineOptions options;
    options.vertex = road_marks_vert;
    options.fragment = road_marks_frag;
    options.colourFormat = kFormat;
    options.hasDepth = false;
    options.vertexBytes = sizeof(RoadMarks::Vertex);
    options.vertexAttributes = kAttributes;
    options.blend = PipelineOptions::Blend::Add;
    stamp_.emplace(device, options);
    options.vertex = picture_vert;
    options.fragment = road_fade_frag;
    options.vertexBytes = 0;
    options.vertexAttributes = {};
    options.blend = PipelineOptions::Blend::Subtract;
    options.pushConstantBytes = sizeof(RoadMarks::Drawing::fades);
    options.pushConstantStages = VK_SHADER_STAGE_FRAGMENT_BIT;
    fade_.emplace(device, options);
}

void RoadSurface::advance(VkCommandBuffer commands, std::size_t frame, bool kept, double seconds,
                          const RoadMarks::Car* car, const WetRoad& water) {
    kept_ = kept && laid_;
    std::optional<RoadMarks::Drawing> work;
    if (kept_) {
        laid_->lay(seconds, car, water.wetness);
        work = laid_->draw(seconds, water.rain);
    } else if (laid_) {
        laid_->clear();
    }
    if (!work && !drawn_)
        // Its layout has to be right even where nothing in it is read
        work = RoadMarks::Drawing{true, {}, {}};
    if (!work)
        return;
    constexpr ImageUse unused{VK_IMAGE_LAYOUT_UNDEFINED, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                              VK_ACCESS_2_NONE};
    transition(commands, marks_.image(), VK_IMAGE_ASPECT_COLOR_BIT, work->clear ? unused : kShaderRead,
               kColourTarget);
    VkRenderingAttachmentInfo target{};
    target.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
    target.imageView = marks_.view();
    target.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    target.loadOp = work->clear ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD;
    target.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    beginRendering(commands, marks_.extent(), target, nullptr);
    if (work->fades != std::array<float, 4>{}) {
        fade_->bind(commands);
        vkCmdPushConstants(commands, fade_->layout(), VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof work->fades,
                           work->fades.data());
        vkCmdDraw(commands, 3, 1, 0, 0);
    }
    if (!work->triangles.empty()) {
        vertices_[frame]->write(std::as_bytes(work->triangles));
        stamp_->bind(commands);
        const VkBuffer vertices = vertices_[frame]->handle();
        constexpr VkDeviceSize start = 0;
        vkCmdBindVertexBuffers(commands, 0, 1, &vertices, &start);
        vkCmdSetCullMode(commands, VK_CULL_MODE_NONE);
        vkCmdSetFrontFace(commands, VK_FRONT_FACE_CLOCKWISE);
        vkCmdDraw(commands, static_cast<std::uint32_t>(work->triangles.size()), 1, 0, 0);
    }
    vkCmdEndRendering(commands);
    transition(commands, marks_.image(), VK_IMAGE_ASPECT_COLOR_BIT, kColourTarget, kShaderRead);
    drawn_ = true;
}

std::array<VkDescriptorImageInfo, 3> RoadSurface::descriptors() const {
    return {rubber_->descriptor(), index_->descriptor(),
            VkDescriptorImageInfo{smooth_.handle(), marks_.view(), kShaderRead.layout}};
}

void RoadSurface::setRubber(double rubber) {
    // At the usual it is as the line was painted; a green road barely shows it
    strength_ = static_cast<float>(js::min(1.0, js::max(0.12, rubber / 0.65)));
}

RoadSurface::Constants RoadSurface::constants() const {
    Constants out;
    out.rubber = rubberPlace_;
    if (!laid_ || !kept_)
        return out;
    const RoadTiles& tiles = laid_->tiles();
    out.rubber[3] = 1.0F;
    out.squares = {static_cast<float>(tiles.x), static_cast<float>(tiles.z),
                   static_cast<float>(1.0 / tiles.side), static_cast<float>(tiles.side / tiles.pixels)};
    out.picture = {static_cast<float>(tiles.across), static_cast<float>(tiles.down),
                   static_cast<float>(1.0 / tiles.width), static_cast<float>(1.0 / tiles.height)};
    out.square = {static_cast<float>(tiles.pixels), strength_};
    return out;
}

} // namespace lcd
