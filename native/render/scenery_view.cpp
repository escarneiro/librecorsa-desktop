#include "render/scenery_view.hpp"

#include "render/in_picture.hpp"
#include "render/scene_format.hpp"
#include "render/upload.hpp"

#include <algorithm>
#include <cmath>
#include <future>
#include <limits>
#include <map>
#include <utility>

namespace lcd {

namespace {

#include "shaders/copies.frag.h"
#include "shaders/copies.vert.h"
#include "shaders/copies_shadow.frag.h"
#include "shaders/copies_shadow.vert.h"

// As in model.glsl, with COPIES
struct PartConstants {
    /// Where the scene is seen from, and what a distance from there is multiplied by to compare it with a
    /// range
    std::array<float, 4> view;
    std::uint32_t material;
    std::uint32_t cascade;
    std::int32_t toColours;
};
static_assert(sizeof(Scenery::Copy) == 64, "as model.glsl's");

constexpr VkShaderStageFlags kBothStages = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;

} // namespace

SceneryView::SceneryView(const Device& device, const ModelView::Around& around,
                         std::shared_ptr<ModelParts> parts, const Scenery& scenery, const ModelView& circuit,
                         std::size_t framesInFlight, bool multisampled)
    : device_(device), around_(around), model_(std::move(parts)), copies_(scenery.copies),
      tiles_(scenery.tiles), blends_(scenery.blends()), city_(scenery.city()),
      multisampled_(multisampled) {
    const std::size_t meshes = model_->rest().size();
    parts_.resize(meshes);
    for (const ModelParts::Part& part : model_->parts())
        parts_[part.node].push_back(part);
    std::vector<double> nearest(meshes, Scenery::kForever);
    std::map<std::array<float, 4>, std::uint32_t> known;
    for (const Scenery::Tile& tile : scenery.tiles) {
        std::vector<std::uint32_t>& of = rangeOf_.emplace_back();
        for (const Scenery::Level& level : tile.levels) {
            const auto range = tile.blends ? level.range : Scenery::Level{}.range;
            const auto [at, isNew] = known.try_emplace(range, static_cast<std::uint32_t>(ranges_.size()));
            if (isNew)
                ranges_.push_back(range);
            of.push_back(at->second);
            for (const Scenery::Group& group : level.groups)
                nearest[group.mesh] = std::min(nearest[group.mesh], level.from);
        }
    }
    for (std::size_t m = 0; m < meshes; m++)
        order_.push_back(m);
    std::ranges::stable_sort(order_, {}, [&](std::size_t m) { return nearest[m]; });
    for (Picture& picture : pictures_) {
        picture.seen.resize(meshes);
        picture.first.resize(meshes);
    }
    createBuffers();
    createSets(circuit, framesInFlight);
    std::future<void> aside = std::async(std::launch::async, [&] { createPipelines(aside_, false); });
    createPipelines(scene_, multisampled_);
    createShadowPipelines();
    aside.get();
}

void SceneryView::setMultisampled(bool multisampled) {
    if (std::exchange(multisampled_, multisampled) != multisampled)
        createPipelines(scene_, multisampled_);
}

void SceneryView::createBuffers() {
    Upload upload(device_);
    const auto keep = [&](std::optional<Buffer>& buffer, std::span<const std::byte> bytes) {
        buffer.emplace(device_, bytes.size(),
                       VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                       Buffer::Memory::Card);
        upload.fill(*buffer, bytes);
    };
    keep(copiesBuffer_, std::as_bytes(std::span(copies_)));
    keep(rangesBuffer_, std::as_bytes(std::span(ranges_)));
    upload.finish();
}

void SceneryView::createSets(const ModelView& circuit, std::size_t framesInFlight) {
    constexpr VkDescriptorType storage = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    constexpr std::uint32_t kBuffers = 3;
    constexpr std::uint32_t kEach = 1 + ModelView::kAside;
    const auto frameSets = static_cast<std::uint32_t>(framesInFlight * kEach);
    const auto copySets = static_cast<std::uint32_t>(framesInFlight * kPictures);
    std::vector<VkDescriptorPoolSize> sizes = ModelView::frameSetSizes(frameSets);
    sizes.push_back({storage, copySets * kBuffers});
    descriptors_.emplace(device_, frameSets + copySets, sizes);
    frameLayout_ = ModelView::makeFrameLayout(*descriptors_);
    std::array<VkDescriptorSetLayoutBinding, kBuffers> bindings{};
    for (std::uint32_t i = 0; i < kBuffers; i++)
        bindings[i] = {i, storage, 1, kBothStages, nullptr};
    copiesLayout_ = descriptors_->layout(bindings);
    told_.resize(framesInFlight);
    for (std::size_t frame = 0; frame < framesInFlight; frame++) {
        for (std::uint32_t i = 0; i < kEach; i++)
            // It has no bones: any buffer does
            ModelView::writeFrameSet(
                *descriptors_, frameSets_.emplace_back(descriptors_->allocate(frameLayout_)), around_,
                *model_, circuit.constants(frame, i == 0 ? std::nullopt : std::optional(i - 1)),
                copiesBuffer_->handle());
        for (Told& told : told_[frame]) {
            told.set = descriptors_->allocate(copiesLayout_);
            const auto whole = [](const Buffer& of) {
                return VkDescriptorBufferInfo{of.handle(), 0, VK_WHOLE_SIZE};
            };
            descriptors_->write(told.set, 0, storage, whole(*copiesBuffer_));
            descriptors_->write(told.set, 1, storage, whole(*rangesBuffer_));
        }
    }
}

void SceneryView::createPipelines(Both& made, bool multisampled) const {
    const std::array layouts{frameLayout_, model_->textureLayout(), copiesLayout_};
    PipelineOptions options;
    options.vertex = copies_vert;
    options.fragment = copies_frag;
    options.colourFormat = kSceneFormat;
    options.samples = sceneSamples(multisampled);
    options.vertexBytes = sizeof(Vertex);
    options.vertexAttributes = kModelVertices;
    options.depthTest = true;
    options.depthWrite = true;
    options.pushConstantBytes = sizeof(PartConstants);
    options.pushConstantStages = kBothStages;
    options.descriptors = layouts;
    const auto make = [&](bool wet) {
        const std::array<VkBool32, 2> choices{VK_FALSE, wet ? VK_TRUE : VK_FALSE};
        PipelineOptions now = options;
        now.choices = choices;
        made[wet ? 1 : 0].solid.emplace(device_, now);
        now.alphaToCoverage = multisampled;
        made[wet ? 1 : 0].cutOut.emplace(device_, now);
    };
    std::future<void> wet = std::async(std::launch::async, make, true);
    make(false);
    wet.get();
}

void SceneryView::createShadowPipelines() {
    const std::array layouts{frameLayout_, model_->textureLayout(), copiesLayout_};
    PipelineOptions options;
    options.vertexBytes = sizeof(Vertex);
    options.depthTest = true;
    options.depthWrite = true;
    options.pushConstantBytes = sizeof(PartConstants);
    options.pushConstantStages = kBothStages;
    options.descriptors = layouts;
    options.vertex = copies_shadow_vert;
    options.vertexAttributes = kShadowVertices;
    shadow_.emplace(device_, options);
    options.fragment = copies_shadow_frag;
    cutShadow_.emplace(device_, options);
}

void SceneryView::prepare(std::size_t frame, const ModelView::Scene& scene, double density, double reach,
                          double cityReach) {
    frame_ = frame;
    density_ = density;
    eye_ = scene.camera.position;
    const double further = city_ ? cityReach : blends_ ? reach : 1.0;
    nearness_ = static_cast<float>(1.0 / further);
    wet_ = scene.wet.road.any();
    picker_.pick(tiles_, eye_, further);
    const Mat4 toPicture = scene.camera.viewProjection(scene.aspect);
    pictures_[kScene].turned = isTurned(scene.camera.axes);
    gather(kScene, picker_.shown(), [&](const Scenery::Tile& tile, std::size_t level) {
        return inPicture(toPicture, tile.centre, tile.reach) ? std::optional(level) : std::nullopt;
    });
    for (std::size_t i = 0; i < kSunCascades; i++) {
        const std::span<const SceneryPicker::Shown> casting =
            scene.shadows == SunShadows::None ? std::span<const SceneryPicker::Shown>() : picker_.casting();
        gather(i, casting, [&](const Scenery::Tile& tile, std::size_t level) {
            return reaches(scene.cascades[i].draw, tile.centre, tile.reach) ? std::optional(level) : std::nullopt;
        });
    }
}

void SceneryView::prepareAside(std::uint32_t picture, const ModelView::Scene& scene) {
    const Mat4 toPicture = scene.camera.viewProjection(scene.aspect);
    pictures_[kFirstAside + picture].turned = isTurned(scene.camera.axes);
    gather(kFirstAside + picture, picker_.shown(), [&](const Scenery::Tile& tile, std::size_t level) {
        return inPicture(toPicture, tile.centre, tile.reach) ? levelAside(tile, level, eye_) : std::nullopt;
    });
}

template <typename InPicture>
void SceneryView::gather(std::size_t picture, std::span<const SceneryPicker::Shown> from,
                         const InPicture& inPicture) {
    Picture& into = pictures_[picture];
    for (std::vector<Seen>& seen : into.seen)
        seen.clear();
    const bool casts = picture < kSunCascades;
    for (const SceneryPicker::Shown& shown : from) {
        const Scenery::Tile& tile = tiles_[shown.tile];
        const std::optional<std::size_t> level = inPicture(tile, shown.level);
        if (!level)
            continue;
        const std::uint32_t range = rangeOf_[shown.tile][*level];
        const std::array<float, 4>& limits = ranges_[range];
        for (const Scenery::Group& group : tile.levels[*level].groups) {
            std::vector<Seen>& seen = into.seen[group.mesh];
            const std::uint32_t end = group.first + drawnOf(group.count, density_);
            for (std::uint32_t copy = group.first; copy < end; copy++) {
                // Those that the shader would fold away aren't worth their triangles
                if (tile.blends && !casts) {
                    const auto& rows = copies_[copy].rows;
                    const float away =
                        std::hypot(rows[0][3] - eye_[0], rows[1][3] - eye_[1], rows[2][3] - eye_[2]) *
                        nearness_;
                    if (away <= limits[0] || away >= limits[3])
                        continue;
                }
                seen.push_back({copy, range});
            }
        }
    }
    tell(picture);
}

void SceneryView::tell(std::size_t picture) {
    Picture& of = pictures_[picture];
    of.total = 0;
    for (const std::size_t mesh : order_) {
        of.first[mesh] = static_cast<std::uint32_t>(of.total);
        of.total += of.seen[mesh].size();
    }
    if (of.total == 0)
        return;
    Told& told = told_[frame_][picture];
    if (const std::size_t bytes = of.total * sizeof(Seen); !told.seen || told.seen->size() < bytes) {
        // The card has finished this frame's last one, and nothing of this one's reads it yet
        told.seen = std::make_unique<Buffer>(device_, bytes + bytes / 2, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                                             Buffer::Memory::Shared);
        descriptors_->write(told.set, 2, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
                            VkDescriptorBufferInfo{told.seen->handle(), 0, VK_WHOLE_SIZE});
    }
    for (const std::size_t mesh : order_)
        if (!of.seen[mesh].empty())
            told.seen->write(std::as_bytes(std::span(of.seen[mesh])),
                             VkDeviceSize{of.first[mesh]} * sizeof(Seen));
}

void SceneryView::bindSets(VkCommandBuffer commands, const Pipeline& pipeline, std::size_t picture) const {
    pipeline.bind(commands);
    const std::size_t aside = picture < kFirstAside ? 0 : picture - kScene;
    vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline.layout(), 0, 1,
                            &frameSets_[frame_ * (1 + ModelView::kAside) + aside], 0, nullptr);
    vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline.layout(), 2, 1,
                            &told_[frame_][picture].set, 0, nullptr);
}

void SceneryView::drawShadow(VkCommandBuffer commands, std::size_t cascade) const {
    const Picture& picture = pictures_[cascade];
    if (picture.total == 0)
        return;
    model_->bind(commands);
    for (const bool cut : {false, true}) {
        const Pipeline& pipeline = cut ? *cutShadow_ : *shadow_;
        bindSets(commands, pipeline, cascade);
        // As ModelView::drawShadow
        vkCmdSetFrontFace(commands, VK_FRONT_FACE_CLOCKWISE);
        for (const std::size_t mesh : order_)
            for (const ModelParts::Part& part : parts_[mesh]) {
                const ModelParts::Look& look = model_->looks()[part.material];
                if (look.cut != cut || picture.seen[mesh].empty() || part.levels[0].indexCount == 0)
                    continue;
                vkCmdSetCullMode(commands, look.doubleSided ? VK_CULL_MODE_NONE : VK_CULL_MODE_FRONT_BIT);
                if (cut)
                    vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline.layout(), 1,
                                            1, &look.textures, 0, nullptr);
                const PartConstants constants{
                    {}, part.material, static_cast<std::uint32_t>(cascade), part.toColours};
                vkCmdPushConstants(commands, pipeline.layout(), kBothStages, 0, sizeof constants, &constants);
                vkCmdDrawIndexed(commands, part.levels[0].indexCount,
                                 static_cast<std::uint32_t>(picture.seen[mesh].size()),
                                 part.levels[0].firstIndex, part.firstVertex, picture.first[mesh]);
            }
    }
}

void SceneryView::draw(VkCommandBuffer commands) const {
    drawAll(commands, kScene, scene_, multisampled_);
}

void SceneryView::drawAside(VkCommandBuffer commands, std::uint32_t picture) const {
    drawAll(commands, kFirstAside + picture, aside_, false);
}

void SceneryView::drawAll(VkCommandBuffer commands, std::size_t picture, const Both& pipelines,
                          bool multisampled) const {
    const Picture& shown = pictures_[picture];
    if (shown.total == 0)
        return;
    const Pipelines& use = pipelines[wet_ ? 1 : 0];
    model_->bind(commands);
    // The cut-outs last: they are the dearer ones
    for (const bool covers : {false, true}) {
        const Pipeline& pipeline = covers && multisampled ? *use.cutOut : *use.solid;
        bindSets(commands, pipeline, picture);
        vkCmdSetFrontFace(commands, shown.turned ? VK_FRONT_FACE_CLOCKWISE : VK_FRONT_FACE_COUNTER_CLOCKWISE);
        for (const std::size_t mesh : order_)
            for (const ModelParts::Part& part : parts_[mesh]) {
                const ModelParts::Look& look = model_->looks()[part.material];
                if (look.coverage != covers || shown.seen[mesh].empty() || part.levels[0].indexCount == 0)
                    continue;
                vkCmdSetCullMode(commands, look.doubleSided ? VK_CULL_MODE_NONE : VK_CULL_MODE_BACK_BIT);
                vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline.layout(), 1, 1,
                                        &look.textures, 0, nullptr);
                const PartConstants constants{
                    {eye_[0], eye_[1], eye_[2], nearness_}, part.material, 0, part.toColours};
                vkCmdPushConstants(commands, pipeline.layout(), kBothStages, 0, sizeof constants, &constants);
                vkCmdDrawIndexed(commands, part.levels[0].indexCount,
                                 static_cast<std::uint32_t>(shown.seen[mesh].size()),
                                 part.levels[0].firstIndex, part.firstVertex, shown.first[mesh]);
            }
    }
}

} // namespace lcd
