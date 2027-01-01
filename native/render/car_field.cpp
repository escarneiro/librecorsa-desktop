#include "render/car_field.hpp"

#include "render/in_picture.hpp"
#include "render/part_constants.hpp"
#include "render/scene_format.hpp"

#include <algorithm>
#include <cmath>
#include <functional>
#include <future>
#include <limits>
#include <stdexcept>
#include <tuple>
#include <utility>

namespace lcd {

namespace {

#include "shaders/coloured_field.frag.h"
#include "shaders/coloured_field.vert.h"
#include "shaders/field.frag.h"
#include "shaders/field.vert.h"
#include "shaders/field_shadow.frag.h"
#include "shaders/field_shadow.vert.h"

// As in model.glsl, with FIELD
struct PartConstants {
    std::uint32_t material;
    std::uint32_t node;
    std::uint32_t part;
    std::uint32_t firstBone;
    std::int32_t toSkinned;
    std::uint32_t cascade;
    std::int32_t toColours;
};
struct CarConstants {
    std::array<float, 4> grime;
    std::array<float, 4> ground;
    std::uint32_t nodes;
    std::uint32_t bones;
    std::uint32_t parts;
    float ghost;
};
struct PartState {
    std::array<float, 3> glow{};
    std::uint32_t glows = 0;
    float share = 1.0F;
    std::uint32_t tyre = kNoTyre;
    std::array<float, 2> unused{};
};
static_assert(sizeof(CarConstants) == 48 && sizeof(PartState) == 32 && sizeof(PartTyre) == 192);
constexpr std::size_t kTyresEach = 4;
constexpr VkShaderStageFlags kBothStages = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
/// Less water than this on a car isn't there
constexpr float kDryCar = 1e-3F;

float distance(const Vec3& a, const Vec3& b) {
    return std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]);
}

template <typename T> std::span<const std::byte> bytesOf(const std::vector<T>& of) {
    return std::as_bytes(std::span(of));
}

} // namespace

CarField::CarField(const Device& device, const ModelView::Around& around, std::vector<Kind> kinds,
                   const ModelView& circuit, std::size_t framesInFlight, bool multisampled)
    : device_(device), around_(around), multisampled_(multisampled) {
    for (Kind& kind : kinds) {
        Model& model = models_.emplace_back();
        model.kind = std::move(kind);
        const ModelParts& parts = *model.kind.model;
        Vec3 low;
        Vec3 high;
        low.fill(std::numeric_limits<float>::max());
        high.fill(std::numeric_limits<float>::lowest());
        for (const ModelParts::Part& part : parts.parts()) {
            model.places[{part.node, part.piece}] = part.index;
            (parts.looks()[part.material].seeThrough ? model.seeThrough : model.solid).push_back(part);
            const Mat4& world = parts.rest()[part.node];
            const Vec3 centre = transform(world, part.centre);
            const float reach = part.reach * stretch(world);
            model.reach = std::max(model.reach, std::hypot(centre[0], centre[1], centre[2]) + reach);
            for (std::size_t i = 0; i < 3; i++) {
                low[i] = std::min(low[i], centre[i] - reach);
                high[i] = std::max(high[i], centre[i] + reach);
            }
        }
        model.size = std::max(high[0] - low[0], high[2] - low[2]);
        const auto order = [&](const ModelParts::Part& part) { return parts.looks()[part.material].order; };
        std::ranges::stable_sort(model.solid, {}, order);
        std::ranges::stable_sort(model.seeThrough, {}, order);
    }
    createSets(circuit, framesInFlight);
    std::future<void> aside = std::async(std::launch::async, [&] { createPipelines(aside_, false); });
    createPipelines(scene_, multisampled_);
    createShadowPipelines();
    aside.get();
}

void CarField::setMultisampled(bool multisampled) {
    if (std::exchange(multisampled_, multisampled) != multisampled)
        createPipelines(scene_, multisampled_);
}

void CarField::createSets(const ModelView& circuit, std::size_t framesInFlight) {
    constexpr VkDescriptorType storage = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    constexpr std::uint32_t kBuffers = 5;
    const std::size_t each = 1 + std::size_t{ModelView::kAside};
    const auto frameSets = static_cast<std::uint32_t>(models_.size() * framesInFlight * each);
    const auto frames = static_cast<std::uint32_t>(framesInFlight);
    std::vector<VkDescriptorPoolSize> sizes = ModelView::frameSetSizes(frameSets);
    sizes.push_back({storage, frames * kBuffers});
    descriptors_.emplace(device_, frameSets + frames, sizes);
    frameLayout_ = ModelView::makeFrameLayout(*descriptors_);
    std::array<VkDescriptorSetLayoutBinding, kBuffers> bindings{};
    for (std::uint32_t i = 0; i < kBuffers; i++)
        bindings[i] = {i, storage, 1, kBothStages, nullptr};
    fieldLayout_ = descriptors_->layout(bindings);

    // Whatever the cars turn out to be
    std::size_t nodes = 1;
    std::size_t parts = 1;
    for (const Model& model : models_) {
        const ModelParts& of = *model.kind.model;
        nodes = std::max(nodes, of.rest().size() + of.boneCount());
        parts = std::max(parts, of.parts().size());
    }
    const auto shared = [&](std::size_t bytes) {
        return std::make_unique<Buffer>(device_, bytes * kMostCars, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                                        Buffer::Memory::Shared);
    };
    for (std::size_t f = 0; f < framesInFlight; f++) {
        Frame& frame = frames_.emplace_back();
        frame.cars = shared(sizeof(CarConstants));
        frame.nodes = shared(sizeof(Mat4) * nodes);
        frame.states = shared(sizeof(PartState) * parts);
        frame.tyres = shared(sizeof(PartTyre) * kTyresEach);
        frame.seen = std::make_unique<Buffer>(device_, sizeof(std::uint32_t) * kSeenEach * kPictures,
                                              VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, Buffer::Memory::Shared);
        frame.set = descriptors_->allocate(fieldLayout_);
        for (std::uint32_t i = 0;
             const auto* buffer : {&frame.cars, &frame.nodes, &frame.states, &frame.tyres, &frame.seen})
            descriptors_->write(frame.set, i++, storage,
                                VkDescriptorBufferInfo{(*buffer)->handle(), 0, VK_WHOLE_SIZE});
        for (Model& model : models_) {
            for (std::uint32_t i = 0; i < each; i++) {
                const VkDescriptorSet set = model.sets.emplace_back(descriptors_->allocate(frameLayout_));
                // Bones are among the nodes here
                ModelView::writeFrameSet(*descriptors_, set, around_, *model.kind.model,
                                         circuit.constants(f, i == 0 ? std::nullopt : std::optional(i - 1)),
                                         frame.nodes->handle());
            }
            model.reflects.push_back(around_.environment.surroundings().imageView);
        }
    }
}

void CarField::createPipelines(Both& made, bool multisampled) const {
    const std::array layouts{frameLayout_, models_.front().kind.model->textureLayout(), fieldLayout_};
    PipelineOptions options;
    const bool coloured =
        std::ranges::any_of(models_, [](const Model& model) { return model.kind.model->coloured(); });
    options.vertex = coloured ? std::span<const std::uint32_t>(coloured_field_vert) : field_vert;
    options.fragment = coloured ? std::span<const std::uint32_t>(coloured_field_frag) : field_frag;
    options.colourFormat = kSceneFormat;
    options.samples = sceneSamples(multisampled);
    options.vertexBytes = sizeof(Vertex);
    options.vertexAttributes = kModelVertices;
    options.depthTest = true;
    options.depthWrite = true;
    options.pushConstantBytes = sizeof(PartConstants);
    options.pushConstantStages = kBothStages;
    options.descriptors = layouts;
    options.depthSetWhileDrawing = true;
    const auto make = [&](bool wet) {
        const std::array<VkBool32, 2> choices{VK_TRUE, wet ? VK_TRUE : VK_FALSE};
        PipelineOptions now = options;
        now.choices = choices;
        made[wet ? 1 : 0].solid.emplace(device_, now);
        now.depthWrite = false;
        now.blend = PipelineOptions::Blend::Over;
        made[wet ? 1 : 0].seeThrough.emplace(device_, now);
    };
    std::future<void> wet = std::async(std::launch::async, make, true);
    make(false);
    wet.get();
}

void CarField::createShadowPipelines() {
    const std::array layouts{frameLayout_, models_.front().kind.model->textureLayout(), fieldLayout_};
    PipelineOptions options;
    options.vertexBytes = sizeof(Vertex);
    options.depthTest = true;
    options.depthWrite = true;
    options.pushConstantBytes = sizeof(PartConstants);
    options.pushConstantStages = kBothStages;
    options.descriptors = layouts;
    options.vertex = field_shadow_vert;
    options.vertexAttributes = kShadowVertices;
    shadow_.emplace(device_, options);
    options.fragment = field_shadow_frag;
    cutShadow_.emplace(device_, options);
}

void CarField::prepare(std::size_t frame, std::span<const FieldCar> cars, const ModelView::Scene& scene,
                       double farPixels, const std::optional<VkDescriptorImageInfo>& reflects) {
    frame_ = frame;
    farPixels_ = farPixels;
    cars = cars.first(std::min(cars.size(), kMostCars));
    fill(cars, scene.carFinishes);
    wet_ = scene.wet.road.any() || (scene.carFinishes && std::ranges::any_of(cars, [](const FieldCar& car) {
                                        return car.grime.wet > kDryCar;
                                    }));
    const VkDescriptorImageInfo picture = reflects.value_or(around_.environment.surroundings());
    for (Model& model : models_) {
        VkImageView& now = model.reflects[frame];
        if (picture.imageView == now)
            continue;
        // The card has finished this frame's last one, and so reads it no longer
        descriptors_->write(model.sets[frame * (1 + ModelView::kAside)], 2,
                            VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, picture);
        now = picture.imageView;
    }
    look(kScene, scene);
    shown_ = {};
    for (const std::vector<Group>& groups : pictures_[kScene].groups)
        for (const Group& group : groups)
            shown_[group.level] += group.count;
    for (std::size_t i = 0; i < kSunCascades; i++)
        lookFromSun(i, scene.cascades[i]);
}

void CarField::fill(std::span<const FieldCar> cars, bool finishes) {
    cars_.clear();
    ghostNodes_.clear();
    std::vector<CarConstants> constants;
    std::vector<Mat4> nodes;
    std::vector<PartState> states;
    std::vector<PartTyre> tyres;
    for (const FieldCar& car : cars) {
        const Model& model = models_.at(car.kind);
        const ModelParts& parts = *model.kind.model;
        if (car.nodes.size() != parts.rest().size() || car.paint >= model.kind.paints.size())
            throw std::logic_error("This isn't a car of that kind");
        if (car.ghost)
            ghostNodes_.emplace(static_cast<std::uint32_t>(cars_.size()), car.nodes);
        cars_.push_back({car.kind, car.paint, car.place, car.plainer});
        const bool detailed = finishes && !car.ghost;
        const auto firstNode = static_cast<std::uint32_t>(nodes.size());
        nodes.insert(nodes.end(), car.nodes.begin(), car.nodes.end());
        const auto firstBone = static_cast<std::uint32_t>(nodes.size());
        for (const ModelParts::Bones& skin : parts.skins())
            for (std::size_t i = 0; i < skin.joints.size(); i++)
                nodes.push_back(multiplied(car.nodes[skin.joints[i]], skin.toJoint[i]));
        const auto firstPart = static_cast<std::uint32_t>(states.size());
        states.resize(states.size() + parts.parts().size());
        constants.push_back(
            {{detailed ? car.grime.dirt : 0.0F, detailed && car.grime.wet > kDryCar ? car.grime.wet : 0.0F,
              car.grime.fast, detailed ? 1.0F : 0.0F},
             car.grime.ground,
             firstNode,
             firstBone,
             firstPart,
             car.ghost.value_or(0.0F)});

        const auto stateAt = [&](std::size_t node, std::size_t piece) -> PartState* {
            const auto found = model.places.find({node, piece});
            return found == model.places.end() ? nullptr : &states[firstPart + found->second];
        };
        for (const PartGlow& glow : car.glow)
            if (PartState* state = stateAt(glow.node, glow.part)) {
                state->glows = glowsThrough(glow.through);
                std::ranges::transform(glow.light, state->glow.begin(),
                                       [](double v) { return static_cast<float>(v); });
            }
        for (const PartShare& share : car.shares)
            if (PartState* state = stateAt(share.at.node, share.at.part))
                state->share = static_cast<float>(share.share);
        for (const ShapedPart& tyre : std::span(car.tyres).first(std::min(car.tyres.size(), kTyresEach)))
            if (PartState* state = stateAt(tyre.at.node, tyre.at.part)) {
                state->tyre = static_cast<std::uint32_t>(tyres.size());
                tyres.push_back(tyreConstants(tyre));
            }
        for (std::size_t p = 0; p < parts.parts().size(); p++)
            if (std::ranges::find(car.hidden, parts.parts()[p].node) != car.hidden.end())
                states[firstPart + p].share = 0.0F;
    }
    const Frame& frame = frames_[frame_];
    if (cars_.empty())
        return;
    frame.cars->write(bytesOf(constants));
    frame.nodes->write(bytesOf(nodes));
    frame.states->write(bytesOf(states));
    if (!tyres.empty())
        frame.tyres->write(bytesOf(tyres));
}

void CarField::look(std::size_t picture, const ModelView::Scene& scene) {
    const Mat4 toPicture = scene.camera.viewProjection(scene.aspect);
    const Vec3& eye = scene.camera.position;
    pictures_[picture].turned = isTurned(scene.camera.axes);
    pictures_[picture].eye = eye;
    std::vector<std::uint32_t>& ghosts = pictures_[picture].ghosts;
    ghosts.clear();
    // A metre's pixels, a metre away
    const double pixels = scene.pixelsTall / (2.0 * std::tan(double{scene.camera.fieldOfView} / 2.0));
    std::array<std::optional<std::size_t>, kMostCars> levels;
    for (std::size_t i = 0; i < cars_.size(); i++) {
        const Seen& car = cars_[i];
        const Model& model = models_[car.model];
        if (!inPicture(toPicture, car.place, model.reach))
            continue;
        if (const auto itself = static_cast<std::uint32_t>(i); ghostNodes_.contains(itself)) {
            ghosts.push_back(itself);
            continue;
        }
        const double away = std::max(0.1, double{distance(car.place, eye)});
        levels[i] = model.size * pixels / away < farPixels_ ? 2U : car.plainer ? 1U : 0U;
    }
    if (!ghosts.empty()) {
        // Each lets the ones behind it through
        std::ranges::stable_sort(ghosts, std::greater<>{},
                                 [&](std::uint32_t car) { return distance(cars_[car].place, eye); });
        frames_[frame_].seen->write(std::as_bytes(std::span(ghosts)),
                                    (picture * kSeenEach + kGhosts) * sizeof(std::uint32_t));
    }
    group(picture, levels, eye);
}

void CarField::lookFromSun(std::size_t cascade, const SunCascade& map) {
    std::array<std::optional<std::size_t>, kMostCars> levels;
    for (std::size_t i = 0; i < cars_.size(); i++)
        // The plainer one's shadow can't be told from the whole one's
        if (!ghostNodes_.contains(static_cast<std::uint32_t>(i)) &&
            reaches(map.draw, cars_[i].place, models_[cars_[i].model].reach))
            levels[i] = 1U;
    group(cascade, levels, {});
}

void CarField::group(std::size_t picture, std::span<const std::optional<std::size_t>> levels,
                     const Vec3& eye) {
    std::vector<std::uint32_t> order;
    for (std::uint32_t i = 0; i < cars_.size(); i++)
        if (levels[i])
            order.push_back(i);
    std::ranges::sort(order, {}, [&](std::uint32_t i) {
        return std::tuple(cars_[i].model, *levels[i], cars_[i].paint, distance(cars_[i].place, eye), i);
    });
    // Each picture has its own stretch of the buffer: this order, and then turned round
    const auto first = static_cast<std::uint32_t>(picture * kSeenEach);
    const auto count = static_cast<std::uint32_t>(order.size());
    std::vector<std::vector<Group>>& groups = pictures_[picture].groups;
    groups.assign(models_.size(), {});
    for (std::uint32_t i = 0; i < count; i++) {
        const Seen& car = cars_[order[i]];
        std::vector<Group>& of = groups[car.model];
        if (of.empty() || of.back().paint != car.paint || of.back().level != *levels[order[i]])
            of.push_back({car.paint, *levels[order[i]], 0, first + i, 0});
        of.back().count++;
        of.back().farFirst = first + count + (count - 1 - i);
    }
    if (order.empty())
        return;
    order.insert(order.end(), order.rbegin(), order.rend());
    frames_[frame_].seen->write(bytesOf(order), VkDeviceSize{first} * sizeof(std::uint32_t));
}

const Pipeline& CarField::bindFor(VkCommandBuffer commands, const Pipeline& pipeline, const Model& model,
                                  std::size_t set) const {
    pipeline.bind(commands);
    const std::size_t at = frame_ * (1 + ModelView::kAside) + set;
    vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline.layout(), 0, 1,
                            &model.sets[at], 0, nullptr);
    vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline.layout(), 2, 1,
                            &frames_[frame_].set, 0, nullptr);
    return pipeline;
}

void CarField::drawShadow(VkCommandBuffer commands, std::size_t cascade) const {
    const Picture& picture = pictures_[cascade];
    for (std::size_t m = 0; m < models_.size() && !cars_.empty(); m++) {
        const Model& model = models_[m];
        const ModelParts& parts = *model.kind.model;
        if (picture.groups[m].empty())
            continue;
        parts.bind(commands);
        const Pipeline* bound = nullptr;
        for (const ModelParts::Part& part : parts.castingParts()) {
            const ModelParts::Look& look = parts.looks()[part.material];
            const Pipeline& pipeline = look.cut ? *cutShadow_ : *shadow_;
            if (&pipeline != bound)
                bound = &bindFor(commands, pipeline, model, 0);
            // As ModelView::drawShadow
            vkCmdSetCullMode(commands, look.doubleSided ? VK_CULL_MODE_NONE : VK_CULL_MODE_FRONT_BIT);
            vkCmdSetFrontFace(commands,
                              part.mirrored ? VK_FRONT_FACE_COUNTER_CLOCKWISE : VK_FRONT_FACE_CLOCKWISE);
            const PartConstants constants{
                part.material,  static_cast<std::uint32_t>(part.node),
                part.index,     part.skin ? parts.skins()[*part.skin].first : kNoBones,
                part.toSkinned, static_cast<std::uint32_t>(cascade),
                part.toColours};
            vkCmdPushConstants(commands, pipeline.layout(), kBothStages, 0, sizeof constants, &constants);
            for (const Group& group : picture.groups[m]) {
                const ModelParts::Part::Triangles& triangles = part.levels[group.level];
                if (triangles.indexCount == 0)
                    continue;
                if (look.cut) {
                    const VkDescriptorSet textures = model.kind.paints[group.paint]->textures(part.material);
                    vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline.layout(), 1,
                                            1, &textures, 0, nullptr);
                }
                vkCmdDrawIndexed(commands, triangles.indexCount, group.count, triangles.firstIndex,
                                 part.firstVertex, group.nearFirst);
            }
        }
    }
}

void CarField::drawSolid(VkCommandBuffer commands) const {
    draw(commands, kScene, scene_, false);
}

void CarField::drawSeeThrough(VkCommandBuffer commands) const {
    draw(commands, kScene, scene_, true);
    drawGhosts(commands, kScene, scene_);
}

void CarField::prepareAside(std::uint32_t picture, const ModelView::Scene& scene) {
    look(kFirstAside + picture, scene);
}

void CarField::drawAsideSolid(VkCommandBuffer commands, std::uint32_t picture) const {
    draw(commands, kFirstAside + picture, aside_, false);
}

void CarField::drawAsideSeeThrough(VkCommandBuffer commands, std::uint32_t picture) const {
    draw(commands, kFirstAside + picture, aside_, true);
    // In the mirrors, but not in what the player's car reflects
    if (picture == ModelView::kMirrorsAside || picture == ModelView::kStripAside)
        drawGhosts(commands, kFirstAside + picture, aside_);
}

void CarField::setPart(VkCommandBuffer commands, const Pipeline& pipeline, const ModelParts& parts,
                       const ModelParts::Part& part, bool turned) {
    const ModelParts::Look& look = parts.looks()[part.material];
    vkCmdSetCullMode(commands, look.doubleSided ? VK_CULL_MODE_NONE : VK_CULL_MODE_BACK_BIT);
    vkCmdSetFrontFace(commands,
                      part.mirrored != turned ? VK_FRONT_FACE_CLOCKWISE : VK_FRONT_FACE_COUNTER_CLOCKWISE);
    vkCmdSetDepthBiasEnable(commands, look.depthBias != 0.0F ? VK_TRUE : VK_FALSE);
    vkCmdSetDepthBias(commands, look.depthBias, 0.0F, look.depthBias);
    vkCmdSetDepthWriteEnable(commands, look.depthWrite ? VK_TRUE : VK_FALSE);
    const PartConstants constants{part.material,  static_cast<std::uint32_t>(part.node),
                                  part.index,     part.skin ? parts.skins()[*part.skin].first : kNoBones,
                                  part.toSkinned, 0,
                                  part.toColours};
    vkCmdPushConstants(commands, pipeline.layout(), kBothStages, 0, sizeof constants, &constants);
}

void CarField::drawGhosts(VkCommandBuffer commands, std::size_t picture, const Both& pipelines) const {
    for (std::size_t i = 0; i < pictures_[picture].ghosts.size(); i++)
        drawGhost(commands, picture, pipelines, i);
}

void CarField::drawGhost(VkCommandBuffer commands, std::size_t picture, const Both& pipelines,
                         std::size_t ghost) const {
    const std::uint32_t which = pictures_[picture].ghosts[ghost];
    const Seen& car = cars_[which];
    const std::vector<Mat4>& nodes = ghostNodes_.at(which);
    const Model& model = models_[car.model];
    const ModelParts& parts = *model.kind.model;
    // Each part lets the ones behind it through: the farthest first
    std::vector<std::pair<float, const ModelParts::Part*>> order;
    for (const std::vector<ModelParts::Part>* list : {&model.solid, &model.seeThrough})
        for (const ModelParts::Part& part : *list)
            if (part.levels[0].indexCount > 0)
                order.emplace_back(distance(transform(nodes[part.node], part.centre), pictures_[picture].eye),
                                   &part);
    std::ranges::stable_sort(order, std::greater<>{}, &std::pair<float, const ModelParts::Part*>::first);
    const Pipeline& pipeline = *pipelines[wet_ ? 1 : 0].seeThrough;
    parts.bind(commands);
    bindFor(commands, pipeline, model, picture - kScene);
    for (const auto& [away, part] : order) {
        setPart(commands, pipeline, parts, *part, pictures_[picture].turned);
        vkCmdSetDepthWriteEnable(commands, VK_FALSE);
        const VkDescriptorSet textures = model.kind.paints[car.paint]->textures(part->material);
        vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline.layout(), 1, 1, &textures,
                                0, nullptr);
        vkCmdDrawIndexed(commands, part->levels[0].indexCount, 1, part->levels[0].firstIndex,
                         part->firstVertex,
                         static_cast<std::uint32_t>(picture * kSeenEach + kGhosts + ghost));
    }
}

void CarField::draw(VkCommandBuffer commands, std::size_t picture, const Both& pipelines,
                    bool seeThrough) const {
    const Picture& shown = pictures_[picture];
    const Pipelines& use = pipelines[wet_ ? 1 : 0];
    const Pipeline& pipeline = seeThrough ? *use.seeThrough : *use.solid;
    for (std::size_t m = 0; m < models_.size() && !cars_.empty(); m++) {
        const Model& model = models_[m];
        const ModelParts& parts = *model.kind.model;
        std::vector<Group> groups = shown.groups[m];
        if (groups.empty())
            continue;
        // What is seen through is laid over what is behind it
        if (seeThrough)
            std::ranges::reverse(groups);
        parts.bind(commands);
        bindFor(commands, pipeline, model, picture - kScene);
        for (const ModelParts::Part& part : seeThrough ? model.seeThrough : model.solid) {
            setPart(commands, pipeline, parts, part, shown.turned);
            // Cars in other paints are drawn together where that doesn't change this material
            VkDescriptorSet bound = VK_NULL_HANDLE;
            for (std::size_t g = 0; g < groups.size();) {
                const std::size_t level = groups[g].level;
                const VkDescriptorSet textures = model.kind.paints[groups[g].paint]->textures(part.material);
                std::uint32_t first = seeThrough ? groups[g].farFirst : groups[g].nearFirst;
                std::uint32_t count = 0;
                for (; g < groups.size() && groups[g].level == level &&
                       model.kind.paints[groups[g].paint]->textures(part.material) == textures;
                     g++)
                    count += groups[g].count;
                const ModelParts::Part::Triangles& triangles = part.levels[level];
                if (triangles.indexCount == 0)
                    continue;
                if (textures != bound)
                    vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline.layout(), 1,
                                            1, &textures, 0, nullptr);
                bound = textures;
                vkCmdDrawIndexed(commands, triangles.indexCount, count, triangles.firstIndex,
                                 part.firstVertex, first);
            }
        }
    }
}

} // namespace lcd
