#include "render/glass_water.hpp"

#include "render/barrier.hpp"
#include "render/depth.hpp"
#include "render/rendering.hpp"
#include "render/scene_format.hpp"
#include "render/screen_pass.hpp"
#include "render/upload.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace lcd {

namespace {

#include "shaders/copy.frag.h"
#include "shaders/glass_beads.frag.h"
#include "shaders/glass_drop.frag.h"
#include "shaders/glass_drop.vert.h"
#include "shaders/glass_water.vert.h"
#include "shaders/picture.vert.h"
#include "shaders/side_window_water.frag.h"
#include "shaders/visor_water.frag.h"
#include "shaders/windscreen_water.frag.h"

constexpr VkFormat kMapFormat = VK_FORMAT_R8G8B8A8_UNORM;
/// No height, and level
constexpr VkClearColorValue kDry{{0.0F, 0.5F, 0.5F, 1.0F}};

constexpr std::size_t kMostDrops = WindscreenWater::Amount{}.drops;
/// Of the largest windscreen there can be, more than twice over; the beads of a larger one aren't drawn
constexpr std::size_t kMostPatches = std::size_t{1} << 16U;

constexpr VkExtent2D kVisorMap{384, 216};
VkExtent2D mapSize(GlassWaterDetail detail) {
    switch (detail) {
    case GlassWaterDetail::Low:
        return {512, 256};
    case GlassWaterDetail::Medium:
        return {1024, 512};
    case GlassWaterDetail::High:
        break;
    }
    return {1536, 768};
}

constexpr VkDescriptorType kUniform = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
constexpr VkDescriptorType kStorage = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
constexpr VkDescriptorType kPicture = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
constexpr VkShaderStageFlags kFragment = VK_SHADER_STAGE_FRAGMENT_BIT;
constexpr VkShaderStageFlags kBothStages = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;

std::array<VkDescriptorPoolSize, 3> poolSizes(std::size_t frames) {
    const auto count = static_cast<std::uint32_t>(frames);
    return {{{kUniform, 2 * count}, {kStorage, count}, {kPicture, 4 * count + 1}}};
}
constexpr std::array kBeadsBindings{VkDescriptorSetLayoutBinding{0, kStorage, 1, kFragment, nullptr}};
constexpr std::array kCopyBindings{VkDescriptorSetLayoutBinding{0, kPicture, 1, kFragment, nullptr}};
constexpr std::array<VkDescriptorSetLayoutBinding, 3> kGlassBindings{{
    {0, kUniform, 1, kBothStages, nullptr},
    {1, kPicture, 1, kFragment, nullptr},
    {2, kPicture, 1, kFragment, nullptr},
}};

constexpr std::array<VkVertexInputAttributeDescription, 2> kDrop{{
    {0, Pipeline::kInstances, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(DrawnDrop, drop)},
    {1, Pipeline::kInstances, VK_FORMAT_R32G32_SFLOAT, offsetof(DrawnDrop, stretch)},
}};
constexpr std::array<VkVertexInputAttributeDescription, 2> kCorner{{
    {0, Pipeline::kVertices, VK_FORMAT_R32G32B32_SFLOAT, offsetof(CarGlass::Corner, place)},
    {1, Pipeline::kVertices, VK_FORMAT_R32G32B32_SFLOAT, offsetof(CarGlass::Corner, normal)},
}};

constexpr std::uint32_t kMapBytes = 6 * sizeof(float);

/// The highest water stands, whatever is drawn first
PipelineOptions mapOptions(std::span<const std::uint32_t> vertex, std::span<const std::uint32_t> fragment) {
    PipelineOptions out;
    out.vertex = vertex;
    out.fragment = fragment;
    out.colourFormat = kMapFormat;
    out.depthTest = true;
    out.depthWrite = true;
    out.pushConstantBytes = kMapBytes;
    out.pushConstantStages = kBothStages;
    return out;
}
PipelineOptions dropOptions() {
    PipelineOptions out = mapOptions(glass_drop_vert, glass_drop_frag);
    out.strip = true;
    out.instanceBytes = sizeof(DrawnDrop);
    out.vertexAttributes = kDrop;
    return out;
}
PipelineOptions beadOptions(const VkDescriptorSetLayout& layout) {
    PipelineOptions out = mapOptions(picture_vert, glass_beads_frag);
    out.descriptors = std::span(&layout, 1);
    return out;
}
PipelineOptions glassOptions(std::span<const std::uint32_t> fragment, const VkDescriptorSetLayout& layout) {
    PipelineOptions out;
    out.vertex = glass_water_vert;
    out.fragment = fragment;
    out.colourFormat = kSceneFormat;
    out.vertexBytes = sizeof(CarGlass::Corner);
    out.vertexAttributes = kCorner;
    // The cabin hides it. The glass itself isn't among the depths, as all that is seen through.
    out.depthTest = true;
    out.blend = PipelineOptions::Blend::Over;
    out.descriptors = std::span(&layout, 1);
    return out;
}
PipelineOptions visorOptions(const VkDescriptorSetLayout& layout) {
    PipelineOptions out = glassOptions(visor_water_frag, layout);
    out.vertex = picture_vert;
    out.vertexBytes = 0;
    out.vertexAttributes = {};
    out.depthTest = false;
    return out;
}

constexpr VkPipelineStageFlags2 kDepthStages =
    VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT;
constexpr ImageUse kDepthDrawing{VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL, kDepthStages,
                                 VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT |
                                     VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT};
/// The other frame in flight's
constexpr ImageUse kDepthBefore{VK_IMAGE_LAYOUT_UNDEFINED, kDepthStages,
                                VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT};
constexpr ImageUse kMapBefore{VK_IMAGE_LAYOUT_UNDEFINED, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                              VK_ACCESS_2_NONE};
constexpr ImageUse kDepthTesting{VK_IMAGE_LAYOUT_DEPTH_READ_ONLY_OPTIMAL, kDepthStages,
                                 VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT};

} // namespace

GlassWater::Map::Map(const Device& device, VkExtent2D size)
    : water(device, kMapFormat, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
            VK_IMAGE_ASPECT_COLOR_BIT),
      depths(device, depth::kFormat, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT, VK_IMAGE_ASPECT_DEPTH_BIT) {
    water.resize(size);
    depths.resize(size);
}

GlassWater::GlassWater(const Device& device, std::size_t framesInFlight)
    : device_(device), sampler_(device),
      descriptors_(device, static_cast<std::uint32_t>(3 * framesInFlight + 1), poolSizes(framesInFlight)),
      beadsLayout_(descriptors_.layout(kBeadsBindings)), glassLayout_(descriptors_.layout(kGlassBindings)),
      copyLayout_(descriptors_.layout(kCopyBindings)), copySet_(descriptors_.allocate(copyLayout_)),
      windscreenMap_(device, mapSize(detail_)), visorMap_(device, kVisorMap),
      copy_(device, kSceneFormat, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
            VK_IMAGE_ASPECT_COLOR_BIT),
      drops_(device, dropOptions()), beads_(device, beadOptions(beadsLayout_)),
      windscreen_(device, glassOptions(windscreen_water_frag, glassLayout_)),
      sides_(device, glassOptions(side_window_water_frag, glassLayout_)),
      visor_(device, visorOptions(glassLayout_)),
      copying_(device, screenPassOptions(copy_frag, kSceneFormat, 0, copyLayout_)) {
    static_assert(sizeof(MapLook) == kMapBytes);
    const auto shared = [&](std::size_t bytes, VkBufferUsageFlags usage) {
        return std::make_unique<Buffer>(device, bytes, usage, Buffer::Memory::Shared);
    };
    for (std::size_t i = 0; i < framesInFlight; i++) {
        Frame& frame = frames_.emplace_back();
        frame.look = shared(sizeof(GlassWaterLook), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT);
        frame.drops = shared(kMostDrops * sizeof(DrawnDrop), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);
        frame.film = shared(kMostPatches * sizeof(std::uint32_t), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
        frame.beads = descriptors_.allocate(beadsLayout_);
        descriptors_.write(frame.beads, 0, kStorage,
                           VkDescriptorBufferInfo{frame.film->handle(), 0, VK_WHOLE_SIZE});
        frame.glass = descriptors_.allocate(glassLayout_);
        frame.visor = descriptors_.allocate(glassLayout_);
        for (const VkDescriptorSet set : {frame.glass, frame.visor})
            descriptors_.write(set, 0, kUniform,
                               VkDescriptorBufferInfo{frame.look->handle(), 0, sizeof(GlassWaterLook)});
    }
    readMaps();
}

void GlassWater::readMaps() const {
    for (const Frame& frame : frames_) {
        const auto picture = [&](const Map& map) {
            return VkDescriptorImageInfo{sampler_.handle(), map.water.view(), kShaderRead.layout};
        };
        descriptors_.write(frame.glass, 1, kPicture, picture(windscreenMap_));
        descriptors_.write(frame.visor, 1, kPicture, picture(visorMap_));
    }
}

void GlassWater::setDetail(GlassWaterDetail detail) {
    detail_ = detail;
    if (windscreenMap_.water.resize(mapSize(detail))) {
        windscreenMap_.depths.resize(mapSize(detail));
        readMaps();
    }
    mapped_ = On::Nothing;
}

void GlassWater::read(const Attachment& scene) {
    scene_ = scene.extent();
    const double scale = detail_ == GlassWaterDetail::Low ? 0.25 : 0.5;
    const auto side = [&](std::uint32_t whole) {
        return std::max(1U, static_cast<std::uint32_t>(std::lround(whole * scale)));
    };
    copy_.resize({side(scene_.width), side(scene_.height)});
    descriptors_.write(copySet_, 0, kPicture,
                       VkDescriptorImageInfo{sampler_.handle(), scene.view(), kShaderRead.layout});
    for (const Frame& frame : frames_)
        for (const VkDescriptorSet set : {frame.glass, frame.visor})
            descriptors_.write(set, 2, kPicture,
                               VkDescriptorImageInfo{sampler_.handle(), copy_.view(), kShaderRead.layout});
}

void GlassWater::setGlass(const CarGlass& glass, bool ownWipers) {
    std::unique_ptr<Buffer> next;
    if (!glass.corners.empty()) {
        const auto corners = std::as_bytes(std::span(glass.corners));
        next = std::make_unique<Buffer>(device_, corners.size(),
                                        VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                                        Buffer::Memory::Card);
        Upload upload(device_);
        upload.fill(*next, corners);
        upload.finish();
    }
    corners_ = std::move(next);
    glass_ = glass.windscreen;
    ownWipers_ = ownWipers;
    sheets_ = glass.sheets;
    mapped_ = On::Nothing;
}

void GlassWater::prepare(std::size_t frame, const WindscreenWater* water, const Mat4& body,
                         const Camera& camera, double light) {
    frame_ = frame;
    on_ = water == nullptr ? On::Nothing : water->on();
    if (on_ == On::Windscreen && !corners_)
        on_ = On::Nothing;
    if (on_ == On::Nothing) {
        mapped_ = On::Nothing;
        return;
    }
    const Frame& f = frames_[frame];
    const std::array<float, 2> pixels{static_cast<float>(scene_.width), static_cast<float>(scene_.height)};
    const GlassWaterLook look = glassWaterLook(*water, glass_ ? &*glass_ : nullptr, ownWipers_, body, camera,
                                               pixels[0] / pixels[1], pixels, light, detail_);
    f.look->write(std::as_bytes(std::span(&look, 1)));
    wetSides_ = look.sides[0] > 0.0F;

    mapDue_ = water->changed() || mapped_ != on_;
    mapped_ = on_;
    if (!mapDue_)
        return;
    std::vector<DrawnDrop> drops = drawnDrops(*water);
    drops.resize(std::min(drops.size(), kMostDrops));
    dropCount_ = static_cast<std::uint32_t>(drops.size());
    if (!drops.empty())
        f.drops->write(std::as_bytes(std::span(drops)));
    const GlassFilm& film = water->film();
    hasBeads_ = on_ == On::Windscreen && film.patches().size() <= kMostPatches;
    if (hasBeads_)
        f.film->write(std::as_bytes(film.patches()));
    mapLook_ = {{look.extent[0], look.extent[1]},
                largestDrawn(on_),
                on_ == On::Visor ? 1.0F : 0.0F,
                {static_cast<std::uint32_t>(film.columns()), static_cast<std::uint32_t>(film.rows())}};
}

void GlassWater::drawMap(VkCommandBuffer commands) {
    if (!mapDue_)
        return;
    const Map& target = map();
    transition(commands, target.water.image(), VK_IMAGE_ASPECT_COLOR_BIT, kMapBefore, kColourTarget);
    transition(commands, target.depths.image(), VK_IMAGE_ASPECT_DEPTH_BIT, kDepthBefore, kDepthDrawing);
    VkRenderingAttachmentInfo colour{};
    colour.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
    colour.imageView = target.water.view();
    colour.imageLayout = kColourTarget.layout;
    colour.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    colour.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    colour.clearValue.color = kDry;
    VkRenderingAttachmentInfo heights = colour;
    heights.imageView = target.depths.view();
    heights.imageLayout = kDepthDrawing.layout;
    heights.storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    heights.clearValue.depthStencil = {depth::kFarthest, 0};
    beginRendering(commands, target.water.extent(), colour, &heights);
    const Frame& frame = frames_[frame_];
    const auto tell = [&](const Pipeline& pipeline) {
        pipeline.bind(commands);
        vkCmdPushConstants(commands, pipeline.layout(), kBothStages, 0, sizeof mapLook_, &mapLook_);
    };
    if (dropCount_ > 0) {
        tell(drops_);
        const VkBuffer drops = frame.drops->handle();
        constexpr VkDeviceSize start = 0;
        vkCmdBindVertexBuffers(commands, Pipeline::kInstances, 1, &drops, &start);
        vkCmdDraw(commands, 4, dropCount_, 0, 0);
    }
    if (hasBeads_) {
        tell(beads_);
        vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, beads_.layout(), 0, 1,
                                &frame.beads, 0, nullptr);
        vkCmdDraw(commands, 3, 1, 0, 0);
    }
    vkCmdEndRendering(commands);
    transition(commands, target.water.image(), VK_IMAGE_ASPECT_COLOR_BIT, kColourTarget, kShaderRead);
}

void GlassWater::draw(VkCommandBuffer commands, const Attachment& scene, const Attachment& depths) const {
    screenPass(commands, copy_, copying_, copySet_, {});
    transition(commands, scene.image(), VK_IMAGE_ASPECT_COLOR_BIT, kShaderRead, kColourTarget);
    transition(commands, depths.image(), VK_IMAGE_ASPECT_DEPTH_BIT, kShaderRead, kDepthTesting);
    VkRenderingAttachmentInfo colour{};
    colour.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
    colour.imageView = scene.view();
    colour.imageLayout = kColourTarget.layout;
    colour.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
    colour.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    VkRenderingAttachmentInfo cabin = colour;
    cabin.imageView = depths.view();
    cabin.imageLayout = kDepthTesting.layout;
    cabin.storeOp = VK_ATTACHMENT_STORE_OP_NONE;
    beginRendering(commands, scene.extent(), colour, &cabin);
    const Frame& frame = frames_[frame_];
    const auto start = [&](const Pipeline& pipeline, const VkDescriptorSet& set) {
        pipeline.bind(commands);
        vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline.layout(), 0, 1, &set, 0,
                                nullptr);
    };
    if (on_ == On::Visor) {
        start(visor_, frame.visor);
        vkCmdDraw(commands, 3, 1, 0, 0);
    } else {
        const VkBuffer corners = corners_->handle();
        constexpr VkDeviceSize none = 0;
        for (const bool side : {false, true}) {
            if (side && !wetSides_)
                continue;
            start(side ? sides_ : windscreen_, frame.glass);
            vkCmdBindVertexBuffers(commands, Pipeline::kVertices, 1, &corners, &none);
            vkCmdSetFrontFace(commands, VK_FRONT_FACE_COUNTER_CLOCKWISE);
            for (const CarGlass::Sheet& sheet : sheets_) {
                if (sheet.side != side)
                    continue;
                vkCmdSetCullMode(commands, sheet.fronts ? VK_CULL_MODE_BACK_BIT : VK_CULL_MODE_FRONT_BIT);
                vkCmdDraw(commands, static_cast<std::uint32_t>(sheet.count), 1,
                          static_cast<std::uint32_t>(sheet.first), 0);
            }
        }
    }
    vkCmdEndRendering(commands);
    transition(commands, scene.image(), VK_IMAGE_ASPECT_COLOR_BIT, kColourTarget, kShaderRead);
    transition(commands, depths.image(), VK_IMAGE_ASPECT_DEPTH_BIT, kDepthTesting, kShaderRead);
}

} // namespace lcd
