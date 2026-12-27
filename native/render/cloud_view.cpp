#include "render/cloud_view.hpp"

#include "core/jsmath.hpp"
#include "embedded/kChances.hpp"
#include "render/air_look.hpp"
#include "render/barrier.hpp"
#include "render/rendering.hpp"
#include "render/scene_format.hpp"
#include "render/screen_pass.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <numeric>

namespace lcd {

namespace {

#include "shaders/cloud_from_sun.comp.h"
#include "shaders/cloud_from_sun_settle.comp.h"
#include "shaders/cloud_march.comp.h"
#include "shaders/cloud_over.frag.h"
#include "shaders/cloud_settle.comp.h"
#include "shaders/cloud_shade.frag.h"

constexpr VkFormat kFormat = VK_FORMAT_R16G16B16A16_SFLOAT;
constexpr VkFormat kFarFormat = VK_FORMAT_R32_SFLOAT;
constexpr VkImageUsageFlags kUsage = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
constexpr VkDescriptorType kTexture = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
constexpr VkDescriptorType kStorage = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
constexpr VkDescriptorType kUniform = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
constexpr VkShaderStageFlags kStages = VK_SHADER_STAGE_COMPUTE_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;

constexpr std::size_t kChanceSize = 128;
static_assert(sizeof kChances == kChanceSize * kChanceSize);

// Where cloud_passes.glsl and the shaders have them, after the atmosphere's tables: first the shapes, their
// detail, the pattern and chance
enum Binding : std::uint32_t {
    kShapes = Atmosphere::kBindings,
    kTold = kShapes + 4,
    kDepths,
    kMapsFound,
    kMapsBefore,
    kMapsNow,
    kMapsRead,
    kFound,
    kFoundFar,
    kFoundRead,
    kBefore,
    kNow,
    kBindingCount
};

VkDescriptorType typeOf(std::uint32_t binding) {
    switch (binding) {
    case kTold:
        return kUniform;
    case kMapsFound:
    case kMapsNow:
    case kFound:
    case kFoundFar:
    case kNow:
        return kStorage;
    default:
        return kTexture;
    }
}

std::array<VkDescriptorSetLayoutBinding, kBindingCount> bindings() {
    std::array<VkDescriptorSetLayoutBinding, kBindingCount> out{};
    for (std::uint32_t i = 0; i < kBindingCount; i++)
        out[i] = {i, typeOf(i), 1, kStages, nullptr};
    return out;
}
constexpr std::array kOverBindings{
    VkDescriptorSetLayoutBinding{0, kTexture, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
    VkDescriptorSetLayoutBinding{1, kTexture, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}};

std::array<VkDescriptorPoolSize, 3> sizes(std::uint32_t sets) {
    std::array<VkDescriptorPoolSize, 3> out{VkDescriptorPoolSize{kTexture, 4},
                                            VkDescriptorPoolSize{kStorage, 0},
                                            VkDescriptorPoolSize{kUniform, 0}};
    for (std::uint32_t i = 0; i < kBindingCount; i++)
        for (VkDescriptorPoolSize& size : out)
            size.descriptorCount += size.type == typeOf(i) ? sets : 0;
    return out;
}

/// As cloud_shade.frag has it
struct Shade {
    float strength;
    float pixels;
};

/// Pixels that one run of the shaders makes, per side
constexpr std::uint32_t kGroup = 8;
VkExtent2D groups(VkExtent2D size) {
    return {(size.width + kGroup - 1) / kGroup, (size.height + kGroup - 1) / kGroup};
}
VkExtent2D quarter(VkExtent2D size) {
    return {(size.width + 3) / 4, (size.height + 3) / 4};
}
constexpr VkExtent2D kMapsSize{kCloudShadowSize, kCloudShadowSize * kCloudCascades};

/// In which frame out of 16 each pixel of 4 x 4 is found
constexpr std::array<std::uint32_t, 16> kTurns{0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5};
constexpr std::uint32_t kSlices = 64;

constexpr VkImageLayout kKept = VK_IMAGE_LAYOUT_GENERAL;
constexpr ImageUse kFresh{VK_IMAGE_LAYOUT_UNDEFINED, VK_PIPELINE_STAGE_2_NONE, VK_ACCESS_2_NONE};
constexpr ImageUse kComputed{kKept, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
                             VK_ACCESS_2_SHADER_STORAGE_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT |
                                 VK_ACCESS_2_SHADER_SAMPLED_READ_BIT};

/// What shaders wrote before can be read, and what they read be written, by all that follows
void await(VkCommandBuffer commands) {
    VkMemoryBarrier2 barrier{};
    barrier.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2;
    barrier.srcStageMask = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
    barrier.srcAccessMask = VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT;
    barrier.dstStageMask = barrier.srcStageMask;
    barrier.dstAccessMask = VK_ACCESS_2_SHADER_STORAGE_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT |
                            VK_ACCESS_2_SHADER_SAMPLED_READ_BIT;
    VkDependencyInfo dependency{};
    dependency.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
    dependency.memoryBarrierCount = 1;
    dependency.pMemoryBarriers = &barrier;
    vkCmdPipelineBarrier2(commands, &dependency);
}

PipelineOptions over(std::span<const std::uint32_t> shader, std::uint32_t constants,
                     const VkDescriptorSetLayout& layout) {
    PipelineOptions out = screenPassOptions(shader, kSceneFormat, constants, layout);
    out.blend = Pipeline::Blend::Over;
    return out;
}

} // namespace

/// As in cloud_passes.glsl
struct CloudView::Told {
    CloudField field;
    CloudCare eyeCare;
    CloudCare sunCare;
    CloudMaps maps;
    CloudMaps mapsBefore;
    Eye eye;
    Eye eyeBefore;
    std::array<std::int32_t, 4> size;
    std::array<std::int32_t, 4> turn;
};

CloudView::CloudView(const Device& device, const Atmosphere& atmosphere, std::size_t framesInFlight)
    : smooth_(device), tiled_(device, SmoothSampler::Past::Again),
      descriptors_(device, static_cast<std::uint32_t>(framesInFlight * 2 + 2),
                   sizes(static_cast<std::uint32_t>(framesInFlight * 2))),
      layout_(descriptors_.layout(bindings())), overLayout_(descriptors_.layout(kOverBindings)),
      mapsFound_(device, kFormat, kUsage, VK_IMAGE_ASPECT_COLOR_BIT),
      maps_{Attachment(device, kFormat, kUsage, VK_IMAGE_ASPECT_COLOR_BIT),
            Attachment(device, kFormat, kUsage, VK_IMAGE_ASPECT_COLOR_BIT)},
      found_(device, kFormat, kUsage, VK_IMAGE_ASPECT_COLOR_BIT),
      foundFar_(device, kFarFormat, kUsage, VK_IMAGE_ASPECT_COLOR_BIT),
      clouds_{Attachment(device, kFormat, kUsage, VK_IMAGE_ASPECT_COLOR_BIT),
              Attachment(device, kFormat, kUsage, VK_IMAGE_ASPECT_COLOR_BIT)},
      fromSun_(device, cloud_from_sun_comp, layout_, 0),
      settleMaps_(device, cloud_from_sun_settle_comp, layout_, 0),
      march_(device, cloud_march_comp, layout_, 0), settle_(device, cloud_settle_comp, layout_, 0),
      shade_(device, over(cloud_shade_frag, sizeof(Shade), layout_)),
      over_(device, over(cloud_over_frag, sizeof(Over), overLayout_)) {
    Upload upload(device);
    const auto table = [&](VkFormat format, std::size_t size, std::size_t depth,
                           std::span<const std::byte> texels, std::uint32_t levels) {
        const auto side = static_cast<std::uint32_t>(size);
        return std::make_unique<TableImage>(device, upload, format,
                                            VkExtent3D{side, side, static_cast<std::uint32_t>(depth)}, texels,
                                            levels);
    };
    using Noise = CloudNoise;
    const Noise noise = cloudNoise();
    tables_ = {table(VK_FORMAT_R8_UNORM, Noise::kShapeSize, Noise::kShapeSize, noise.shape, 1),
               table(VK_FORMAT_R8_UNORM, Noise::kDetailSize, Noise::kDetailSize, noise.detail, 1),
               table(VK_FORMAT_R8G8B8A8_UNORM, Noise::kPatternSize, 1, noise.pattern,
                     static_cast<std::uint32_t>(std::bit_width(Noise::kPatternSize))),
               table(VK_FORMAT_R8_UNORM, kChanceSize, 1, std::as_bytes(std::span(kChances)), 1)};
    upload.finish();
    for (std::size_t i = 0; i < framesInFlight; i++) {
        told_.push_back(std::make_unique<Buffer>(device, sizeof(Told), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT,
                                                 Buffer::Memory::Shared));
        for (std::size_t kept = 0; kept < 2; kept++) {
            const VkDescriptorSet set = sets_.emplace_back(descriptors_.allocate(layout_));
            atmosphere.write(descriptors_, set);
            for (std::uint32_t t = 0; t < tables_.size(); t++)
                descriptors_.write(set, kShapes + t, kTexture, tables_[t]->reading(tiled_.handle()));
            descriptors_.write(set, kTold, kUniform,
                               VkDescriptorBufferInfo{told_.back()->handle(), 0, sizeof(Told)});
        }
    }
    for (VkDescriptorSet& set : overSets_)
        set = descriptors_.allocate(overLayout_);
}

void CloudView::read(const Attachment& depths, CloudDetail detail) {
    detail_ = detail;
    shown_.reset();
    before_.reset();
    if (detail == CloudDetail::None)
        return;
    const auto side = [&](std::uint32_t scene) {
        return static_cast<std::uint32_t>(std::max(std::round(scene * cloudScale(detail)), 1.0));
    };
    const VkExtent2D size{side(depths.extent().width), side(depths.extent().height)};
    // Whichever is made again starts over, and the rest with it
    fresh_ = true;
    mapsFound_.resize(kMapsSize);
    found_.resize(quarter(size));
    foundFar_.resize(quarter(size));
    for (std::size_t i = 0; i < 2; i++) {
        maps_[i].resize(kMapsSize);
        clouds_[i].resize(size);
    }
    const auto reads = [&](const Attachment& from) {
        return VkDescriptorImageInfo{smooth_.handle(), from.view(), kKept};
    };
    const auto writes = [&](const Attachment& to) {
        return VkDescriptorImageInfo{VK_NULL_HANDLE, to.view(), kKept};
    };
    const VkDescriptorImageInfo depthsRead{smooth_.handle(), depths.view(), kShaderRead.layout};
    for (std::size_t i = 0; i < sets_.size(); i++) {
        const VkDescriptorSet set = sets_[i];
        const std::size_t now = i % 2;
        const std::size_t before = 1 - now;
        descriptors_.write(set, kDepths, kTexture, depthsRead);
        descriptors_.write(set, kMapsFound, kStorage, writes(mapsFound_));
        descriptors_.write(set, kMapsBefore, kTexture, reads(maps_[before]));
        descriptors_.write(set, kMapsNow, kStorage, writes(maps_[now]));
        descriptors_.write(set, kMapsRead, kTexture, reads(maps_[now]));
        descriptors_.write(set, kFound, kStorage, writes(found_));
        descriptors_.write(set, kFoundFar, kStorage, writes(foundFar_));
        descriptors_.write(set, kFoundRead, kTexture, reads(found_));
        descriptors_.write(set, kBefore, kTexture, reads(clouds_[before]));
        descriptors_.write(set, kNow, kStorage, writes(clouds_[now]));
    }
    for (std::size_t i = 0; i < 2; i++) {
        descriptors_.write(overSets_[i], 0, kTexture, reads(clouds_[i]));
        descriptors_.write(overSets_[i], 1, kTexture, depthsRead);
    }
}

void CloudView::prepare(std::size_t frame, const ShownClouds& clouds, const SkyMoment& moment,
                        const Camera& camera) {
    before_ = shown_;
    shown_.reset();
    if (detail_ == CloudDetail::None)
        return;
    const CloudSky sky = cloudSky(clouds.recipe, moment.cloud, moment.rain);
    if (!sky.any())
        return;
    const VkExtent2D size = clouds_[0].extent();
    const VkExtent2D low = found_.extent();
    const float aspect = static_cast<float>(size.width) / static_cast<float>(size.height);
    const std::array<float, 4> sun = airLook(moment, 0.0).toSun;
    // By night the sun lights no cloud
    const std::size_t count = nightShare(moment.elevation) < 1.0 ? cloudMapCount(detail_) : 0;
    const CloudMaps maps =
        cloudMaps(cloudCascades(camera, aspect, {sun[0], sun[1], sun[2]}, std::max<std::size_t>(count, 1)),
                  camera, count);
    const PictureRays rays = pictureRays(camera, aspect);
    Eye eye{
        rays.right, rays.up, rays.back, {camera.position[0], camera.position[1], camera.position[2], 1.0F}};
    eye.right[3] = Camera::kNearest;
    eye.up[3] = static_cast<float>(kCloudShadowReach);

    const CloudLook look = cloudLook(moment);
    const double height = std::max(0.0, static_cast<double>(camera.position[1]));
    Over laid{eye.right, eye.up, eye.back, {}, 0.0F, 0.0F, 0.0F};
    laid.up[3] = camera.position[1];
    for (std::size_t i = 0; i < 3; i++)
        laid.glow[i] = static_cast<float>(look.nightGlow[i]);
    laid.glow[3] = static_cast<float>(look.brightness);
    laid.grey = static_cast<float>(look.grey);
    laid.haze =
        static_cast<float>(clamp((sky.coverage - 0.2) / 0.2, 0.0, 1.0) * 3e-5 * std::exp(-1e-3 * height));
    laid.under = static_cast<float>(underClouds(sky));
    shown_ = Shown{
        frame, before_ ? 1 - before_->kept : 0,
        maps,  eye,
        laid,  detail_ == CloudDetail::High && count > 0 ? static_cast<float>(look.groundShadow) : 0.0F};

    const auto turn =
        static_cast<std::int32_t>(std::ranges::find(kTurns, count_ % kTurns.size()) - kTurns.begin());
    Told told{cloudField(clouds.recipe, sky, clouds.drifted, {sun[0], sun[1], sun[2], 0.0F}),
              cloudCare(detail_),
              sunCare(detail_),
              maps,
              before_ ? before_->maps : CloudMaps{},
              eye,
              before_ ? before_->eye : Eye{},
              {static_cast<std::int32_t>(size.width), static_cast<std::int32_t>(size.height),
               static_cast<std::int32_t>(low.width), static_cast<std::int32_t>(low.height)},
              {turn % 4, turn / 4, static_cast<std::int32_t>(count_ % kSlices), 0}};
    told_[frame]->write(std::as_bytes(std::span(&told, 1)));
    count_++;
}

void CloudView::drawFromSun(VkCommandBuffer commands) const {
    if (!shown_)
        return;
    if (fresh_)
        for (const Attachment* made :
             {&mapsFound_, &maps_[0], &maps_[1], &found_, &foundFar_, &clouds_[0], &clouds_[1]})
            transition(commands, made->image(), VK_IMAGE_ASPECT_COLOR_BIT, kFresh, kComputed);
    fresh_ = false;
    // The last frame's
    await(commands);
    const auto count = static_cast<std::uint32_t>(shown_->maps.right[3]);
    if (count == 0)
        return;
    const VkExtent2D size = groups({kMapsSize.width, static_cast<std::uint32_t>(kCloudShadowSize) * count});
    fromSun_.run(commands, set(), {}, size);
    await(commands);
    settleMaps_.run(commands, set(), {}, size);
    await(commands);
}

void CloudView::drawShade(VkCommandBuffer commands, const Attachment& scene) const {
    if (!shown_ || shown_->shade <= 0.0F)
        return;
    const std::array<float, 4>& up = shown_->eye.up;
    const Shade shade{shown_->shade,
                      0.5F * static_cast<float>(scene.extent().height) / std::hypot(up[0], up[1], up[2])};
    lay(commands, scene, shade_, set(), std::as_bytes(std::span(&shade, 1)));
}

void CloudView::draw(VkCommandBuffer commands, const Attachment& scene) const {
    if (!shown_)
        return;
    march_.run(commands, set(), {}, groups(found_.extent()));
    await(commands);
    settle_.run(commands, set(), {}, groups(clouds_[0].extent()));
    await(commands);
    lay(commands, scene, over_, overSets_[shown_->kept], std::as_bytes(std::span(&shown_->over, 1)));
}

void CloudView::lay(VkCommandBuffer commands, const Attachment& scene, const Pipeline& pipeline,
                    VkDescriptorSet set, std::span<const std::byte> constants) const {
    transition(commands, scene.image(), VK_IMAGE_ASPECT_COLOR_BIT, kShaderRead, kColourTarget);
    VkRenderingAttachmentInfo colour{};
    colour.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
    colour.imageView = scene.view();
    colour.imageLayout = kColourTarget.layout;
    colour.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
    colour.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    beginRendering(commands, scene.extent(), colour, nullptr);
    pipeline.bind(commands);
    vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline.layout(), 0, 1, &set, 0,
                            nullptr);
    vkCmdPushConstants(commands, pipeline.layout(), VK_SHADER_STAGE_FRAGMENT_BIT, 0,
                       static_cast<std::uint32_t>(constants.size()), constants.data());
    vkCmdDraw(commands, 3, 1, 0, 0);
    vkCmdEndRendering(commands);
    transition(commands, scene.image(), VK_IMAGE_ASPECT_COLOR_BIT, kColourTarget, kShaderRead);
}

} // namespace lcd
