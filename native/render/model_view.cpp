#include "render/model_view.hpp"

#include "render/in_picture.hpp"
#include "render/part_constants.hpp"
#include "render/scene_format.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <future>
#include <stdexcept>
#include <utility>

namespace lcd {

namespace {

#include "shaders/coloured.frag.h"
#include "shaders/coloured.vert.h"
#include "shaders/model.frag.h"
#include "shaders/model.vert.h"
#include "shaders/shadow.frag.h"
#include "shaders/shadow.vert.h"

// These four are as in model.glsl

constexpr std::size_t kTyres = 4;

/// headlamp.glsl's
struct HeadlampConstants {
    std::array<float, 4> at;
    std::array<float, 4> aim;
    std::array<float, 4> light;
};

/// As wet_lamp.glsl's
struct WetLampConstants {
    std::array<float, 4> at;
    std::array<float, 4> light;
    std::array<float, 4> aim;
};
struct WetBeamConstants {
    std::array<float, 4> at;
    std::array<float, 4> aim;
};

struct FrameConstants {
    Mat4 viewProjection;
    std::array<float, 4> right;
    std::array<float, 4> up;
    std::array<float, 4> back;
    std::array<float, 4> eye;
    Daylight daylight;
    std::array<Mat4, kSunCascades> shadowDraw;
    std::array<Mat4, kSunCascades> shadowLook;
    std::array<std::array<float, 4>, kSunCascades> shadowDepths;
    /// How wide an edge may be (pixels of the map), and whether it grows with the distance to what throws it;
    /// 0 for none
    std::array<float, 4> shadowEdge;
    /// Whether there are several samples for each pixel, whether the ground has its detail, and how far that
    /// is blurred along x and z (m)
    std::array<float, 4> several;
    RoadSurface::Constants road;
    // As model.glsl's
    std::array<float, 4> roadWater;
    std::array<float, 4> roadRain;
    std::array<float, 4> roadAround;
    std::array<float, 4> roadLamps;
    std::array<WetLampConstants, kMostRoadLamps> wetLamps;
    std::array<WetBeamConstants, kMostRoadBeams> wetBeams;
    std::array<WetBeamConstants, kMostOthersBeams> othersBeams;
    /// How dirty the car is, how wet and how fast, and whether a car's surfaces have their detail
    std::array<float, 4> carGrime;
    std::array<float, 4> carGround;
    /// DryCabin
    std::array<float, 4> dryGlass;
    std::array<float, 4> dryDoors;
    std::array<TyreShapeConstants, kTyres> tyres;
    std::array<std::array<float, 4>, kTyres> tyreLooks;
    std::array<std::array<float, 4>, kTyres> tyreFits;
    std::array<HeadlampConstants, ModelView::kHeadlamps> headlamps;
};
/// Less water than this on a car isn't there
constexpr float kDryCar = 1e-3F;
/// A lamp that the wet road mirrors is at least this large (m)
constexpr double kLeastLamp = 0.02;
/// The width of an edge that is the same everywhere (pixels of the map)
constexpr float kEvenEdge = 2.5F;

struct PartConstants {
    Mat4 world;
    std::uint32_t material;
    std::uint32_t firstBone;
    std::int32_t toSkinned;
    std::uint32_t glows;
    std::array<float, 3> glow;
    std::uint32_t cascade;
    float share;
    std::uint32_t tyre;
    std::int32_t toColours;
};
static_assert(offsetof(PartConstants, glow) == 80 && sizeof(PartConstants) <= 128, "as model.glsl's, and what every card takes");

std::array<float, 4> four(const std::array<double, 3>& v, double last) {
    return {static_cast<float>(v[0]), static_cast<float>(v[1]), static_cast<float>(v[2]),
            static_cast<float>(last)};
}

std::array<float, 4> four(const Vec3& v) {
    return {v[0], v[1], v[2], 0.0F};
}

std::array<float, 4> four(const Vector3& v, double last) {
    return four(std::array{v.x, v.y, v.z}, last);
}

/// A cable far away is drawn wider than it is (model.vert), by less than this (m)
constexpr float kWiden = 2.0F;

} // namespace

ModelView::ModelView(const Device& device, const Around& around, std::shared_ptr<ModelParts> parts,
                     std::size_t framesInFlight, bool multisampled, bool aside)
    : device_(device), around_(around), model_(std::move(parts)), nodes_(model_->rest()),
      boneMatrices_(model_->boneCount()) {
    scene_.multisampled = multisampled;
    if (aside)
        aside_.emplace();
    createDescriptors(framesInFlight);
    for (Target* target : {&scene_, aside_ ? &*aside_ : nullptr})
        if (target != nullptr) {
            arrange(*target);
            createPipelines(*target);
        }
    createShadowPipelines();
}

void ModelView::setMultisampled(bool multisampled) {
    if (multisampled == scene_.multisampled)
        return;
    scene_.multisampled = multisampled;
    arrange(scene_);
    createPipelines(scene_);
}

void ModelView::arrange(Target& target) const {
    target.solidParts.clear();
    target.seeThroughParts.clear();
    for (const Part& part : model_->parts()) {
        const ModelParts::Look& look = model_->looks()[part.material];
        (look.seeThrough || (look.sparse && !target.multisampled) ? target.seeThroughParts
                                                                  : target.solidParts)
            .push_back(part);
    }
    // Lower orders first, as Three.js draws them, and in each the cut-outs last: they are the dearer ones
    std::ranges::stable_sort(target.solidParts, {}, [&](const Part& part) {
        return std::pair(model_->looks()[part.material].order, model_->looks()[part.material].coverage);
    });
}

VkDescriptorSetLayout ModelView::makeFrameLayout(Descriptors& descriptors) {
    constexpr VkShaderStageFlags fragment = VK_SHADER_STAGE_FRAGMENT_BIT;
    constexpr VkDescriptorType uniform = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
    constexpr VkDescriptorType storage = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    constexpr VkDescriptorType texture = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    const std::array bindings{
        VkDescriptorSetLayoutBinding{0, uniform, 1, VK_SHADER_STAGE_VERTEX_BIT | fragment, nullptr},
        VkDescriptorSetLayoutBinding{1, storage, 1, VK_SHADER_STAGE_VERTEX_BIT | fragment, nullptr},
        VkDescriptorSetLayoutBinding{2, texture, 1, fragment, nullptr},
        VkDescriptorSetLayoutBinding{3, texture, 1, fragment, nullptr},
        VkDescriptorSetLayoutBinding{4, storage, 1, VK_SHADER_STAGE_VERTEX_BIT, nullptr},
        VkDescriptorSetLayoutBinding{5, storage, 1, VK_SHADER_STAGE_VERTEX_BIT, nullptr},
        VkDescriptorSetLayoutBinding{6, texture, 1, fragment, nullptr},
        VkDescriptorSetLayoutBinding{7, texture, 1, fragment, nullptr},
        VkDescriptorSetLayoutBinding{8, texture, 1, fragment, nullptr},
        VkDescriptorSetLayoutBinding{9, texture, 1, fragment, nullptr},
        VkDescriptorSetLayoutBinding{10, texture, 1, fragment, nullptr},
        VkDescriptorSetLayoutBinding{11, storage, 1, VK_SHADER_STAGE_VERTEX_BIT, nullptr}};
    return descriptors.layout(bindings);
}

void ModelView::writeFrameSet(const Descriptors& descriptors, VkDescriptorSet set, const Around& around,
                              const ModelParts& model, VkBuffer constants, VkBuffer bones) {
    constexpr VkDescriptorType storage = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    constexpr VkDescriptorType texture = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    const auto whole = [](VkBuffer buffer) { return VkDescriptorBufferInfo{buffer, 0, VK_WHOLE_SIZE}; };
    descriptors.write(set, 0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, whole(constants));
    descriptors.write(set, 1, storage, whole(model.materials().handle()));
    descriptors.write(set, 2, texture, around.environment.surroundings());
    descriptors.write(set, 3, texture, around.environment.reflectionTable());
    descriptors.write(set, 4, storage, whole(model.skinned().handle()));
    descriptors.write(set, 5, storage, whole(bones));
    descriptors.write(set, 6, texture, around.shadow.descriptor());
    for (std::uint32_t binding = 7; const VkDescriptorImageInfo& picture : around.road.descriptors())
        descriptors.write(set, binding++, texture, picture);
    descriptors.write(set, 10, texture, around.environment.surroundings());
    descriptors.write(set, 11, storage, whole(model.colours().handle()));
}

std::vector<VkDescriptorPoolSize> ModelView::frameSetSizes(std::uint32_t sets) {
    return {{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, sets},
            {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, sets * 4},
            {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, sets * 7}};
}

void ModelView::createDescriptors(std::size_t framesInFlight) {
    const std::size_t each = 1 + (aside_ ? std::size_t{kAside} : 0);
    const auto sets = static_cast<std::uint32_t>(framesInFlight * each);
    descriptors_.emplace(device_, sets, frameSetSizes(sets));
    frameLayout_ = makeFrameLayout(*descriptors_);

    reflects_.assign(framesInFlight, around_.environment.surroundings().imageView);
    mirrored_ = reflects_;
    for (std::size_t i = 0; i < framesInFlight; i++)
        bones_.push_back(std::make_unique<Buffer>(device_, std::span(boneMatrices_).size_bytes(),
                                                  VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                                                  Buffer::Memory::Shared));
    const auto addPicture = [&](Target& target, std::size_t frame) {
        target.constants.push_back(std::make_unique<Buffer>(
            device_, sizeof(FrameConstants), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, Buffer::Memory::Shared));
        writeFrameSet(*descriptors_, target.sets.emplace_back(descriptors_->allocate(frameLayout_)), around_,
                      *model_, target.constants.back()->handle(), bones_[frame]->handle());
    };
    for (std::size_t frame = 0; frame < framesInFlight; frame++) {
        addPicture(scene_, frame);
        for (std::size_t i = 0; aside_ && i < kAside; i++)
            addPicture(*aside_, frame);
    }
}

VkBuffer ModelView::constants(std::size_t frame, std::optional<std::uint32_t> aside) const {
    return (aside ? aside_->constants[frame * kAside + *aside] : scene_.constants[frame])->handle();
}

void ModelView::setPaint(const LiveryPaint& paint) {
    if (paint.coats.empty() && !paint_)
        return;
    auto next = std::make_unique<ModelParts::Paint>(device_, *model_, paint);
    // The frames in flight may still read the last one
    device_.waitIdle();
    paint_ = std::move(next);
}

void ModelView::createPipelines(Target& target) const {
    const std::array layouts{frameLayout_, model_->textureLayout()};
    PipelineOptions options;
    // Shaders of their own for coloured vertices, so that the others' pixels pay nothing for them
    options.vertex = model_->coloured() ? std::span<const std::uint32_t>(coloured_vert) : model_vert;
    options.fragment = model_->coloured() ? std::span<const std::uint32_t>(coloured_frag) : model_frag;
    options.colourFormat = kSceneFormat;
    options.samples = sceneSamples(target.multisampled);
    options.vertexBytes = sizeof(Vertex);
    options.vertexAttributes = kModelVertices;
    options.depthTest = true;
    options.depthWrite = true;
    options.pushConstantBytes = sizeof(PartConstants);
    options.pushConstantStages = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
    options.descriptors = layouts;
    options.depthSetWhileDrawing = true;
    const auto make = [&](bool wet) {
        const std::array<VkBool32, 2> choices{model_->finishes() ? VK_TRUE : VK_FALSE, wet ? VK_TRUE : VK_FALSE};
        PipelineOptions now = options;
        now.choices = choices;
        Target::Pipelines& made = wet ? target.wet : target.dry;
        made.solid.emplace(device_, now);
        now.alphaToCoverage = true;
        made.cutOut.emplace(device_, now);
        now.alphaToCoverage = false;
        // Glass hides nothing, so that what is behind it can still be drawn (depthSetWhileDrawing)
        now.depthWrite = false;
        now.blend = PipelineOptions::Blend::Over;
        made.seeThrough.emplace(device_, now);
    };
    // Most of a model's loading is the card's program being made: both at once
    std::future<void> wet = std::async(std::launch::async, make, true);
    make(false);
    wet.get();
}

void ModelView::createShadowPipelines() {
    const std::array layouts{frameLayout_, model_->textureLayout()};
    PipelineOptions options;
    options.vertexBytes = sizeof(Vertex);
    options.depthTest = true;
    options.pushConstantBytes = sizeof(PartConstants);
    options.pushConstantStages = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
    options.descriptors = layouts;

    options.vertex = shadow_vert;
    options.vertexAttributes = kShadowVertices;
    options.depthWrite = true;
    shadow_.emplace(device_, options);
    options.fragment = shadow_frag;
    cutShadow_.emplace(device_, options);
}

void ModelView::prepare(std::size_t frame, const Shown& shown, const Scene& scene) {
    const std::span<const Mat4> nodes = shown.nodes;
    if (!nodes.empty() && nodes.size() != nodes_.size())
        throw std::logic_error("These aren't the model's nodes");
    const std::span<const Mat4> from = nodes.empty() ? std::span<const Mat4>(model_->rest()) : nodes;
    nodes_.assign(from.begin(), from.end());
    hidden_.assign(nodes_.size(), false);
    for (const std::size_t node : shown.hidden)
        hidden_.at(node) = true;
    unseen_ = hidden_;
    for (const std::size_t node : shown.unseen)
        unseen_.at(node) = true;
    glow_.clear();
    for (const PartGlow& part : shown.glowing)
        glow_[{part.node, part.part}] = part;
    shares_.clear();
    for (const PartShare& part : shown.shares)
        shares_[{part.at.node, part.at.part}] = part.share;
    tyres_.clear();
    shapes_.clear();
    for (const ShapedPart& tyre : shown.tyres.first(std::min(shown.tyres.size(), kTyres))) {
        tyres_[{tyre.at.node, tyre.at.part}] = static_cast<std::uint32_t>(shapes_.size());
        shapes_.push_back(tyre);
    }
    remade_.clear();
    for (const PartMaterial& part : shown.materials)
        remade_[{part.at.node, part.at.part}] = static_cast<std::uint32_t>(part.material);
    if (!model_->skins().empty()) {
        for (const ModelParts::Bones& skin : model_->skins())
            for (std::size_t i = 0; i < skin.joints.size(); i++)
                boneMatrices_[skin.first + i] = multiplied(nodes_[skin.joints[i]], skin.toJoint[i]);
        bones_[frame]->write(std::as_bytes(std::span(boneMatrices_)));
    }
    const auto show = [&](std::uint32_t binding, const std::optional<VkDescriptorImageInfo>& wanted,
                          VkImageView& now) {
        const VkDescriptorImageInfo picture = wanted.value_or(around_.environment.surroundings());
        if (picture.imageView == now)
            return;
        // The card has finished this frame's last one, and so reads it no longer
        descriptors_->write(scene_.sets[frame], binding, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, picture);
        now = picture.imageView;
    };
    show(2, shown.reflects, reflects_[frame]);
    show(10, shown.mirrored ? std::optional(shown.mirrored->picture) : std::nullopt, mirrored_[frame]);
    beams_.assign(shown.beams.begin(), shown.beams.end());
    beamsShaped_ = shown.beamsShaped;
    mirroredFrom_ = shown.mirrored ? std::optional(shown.mirrored->from) : std::nullopt;
    aim(scene_, frame, scene);
}

void ModelView::prepareAside(std::size_t frame, std::uint32_t picture, const Scene& scene) {
    aim(*aside_, frame * kAside + picture, scene);
}

void ModelView::aim(Target& target, std::size_t picture, const Scene& scene) {
    const Camera::Axes& axes = scene.camera.axes;
    target.toPicture = scene.camera.viewProjection(scene.aspect);
    target.turned = isTurned(axes);
    const WetRoad& road = scene.wet.road;
    const float carWet = scene.carFinishes ? scene.grime.wet : 0.0F;
    target.rainy = road.any() || carWet > kDryCar;
    const Vec3 eye = scene.camera.position;
    const float pixel = 2.0F * std::tan(scene.camera.fieldOfView / 2.0F) / scene.pixelsTall;
    FrameConstants constants{
        target.toPicture,
        four(axes.right),
        {axes.up[0], axes.up[1], axes.up[2], target.turned ? -1.0F : 1.0F},
        four(axes.back),
        {eye[0], eye[1], eye[2], pixel},
        scene.daylight,
        {},
        {},
        {},
        {},
        {target.multisampled ? 1.0F : 0.0F, scene.groundDetail ? 1.0F : 0.0F, scene.groundBlur[0],
         scene.groundBlur[1]},
        around_.road.constants(),
        four(std::array{road.wetness, road.lineWetness, road.puddles}, road.linePuddles),
        four(std::array{road.rain, scene.wet.rings, static_cast<double>(scene.wet.detail)},
             around_.road.drying() ? 1.0 : 0.0),
        {},
        {static_cast<float>(scene.wet.lamps.size()), static_cast<float>(scene.wet.beams.size()),
         static_cast<float>(beams_.size()), beamsShaped_ ? 1.0F : 0.0F},
        {},
        {},
        {},
        {scene.carFinishes ? scene.grime.dirt : 0.0F, carWet > kDryCar ? carWet : 0.0F, scene.grime.fast,
         scene.carFinishes ? 1.0F : 0.0F},
        scene.grime.ground,
        scene.grime.dry.glass,
        scene.grime.dry.doors,
        {},
        {},
        {},
        {}};
    // The other pictures are what the car's surroundings are made of, or show them from elsewhere
    if (mirroredFrom_ && &target == &scene_)
        constants.roadAround = {(*mirroredFrom_)[0], (*mirroredFrom_)[1], (*mirroredFrom_)[2], 1.0F};
    std::ranges::transform(scene.wet.lamps, constants.wetLamps.begin(), [](const RoadLamp& lamp) {
        return WetLampConstants{four(lamp.at, std::max(kLeastLamp, lamp.radius)), four(lamp.light, 0.0),
                                four(lamp.aim.value_or(Vector3{0.0, 0.0, 1.0}), lamp.aim ? lamp.edge : -2.0)};
    });
    const auto lit = [](const RoadBeam& beam) {
        return WetBeamConstants{four(beam.at, beam.strength), four(beam.aim, std::max(1.0, beam.range))};
    };
    std::ranges::transform(scene.wet.beams, constants.wetBeams.begin(), lit);
    std::ranges::transform(beams_, constants.othersBeams.begin(), lit);
    for (std::size_t i = 0; i < std::min(scene.headlamps.size(), kHeadlamps); i++) {
        const LampSpot& lamp = scene.headlamps[i];
        const auto three = [](const auto& a, const auto& b, const auto& c, double w) {
            return std::array{static_cast<float>(a), static_cast<float>(b), static_cast<float>(c),
                              static_cast<float>(w)};
        };
        constants.headlamps[i] = {three(lamp.position.x, lamp.position.y, lamp.position.z, lamp.range),
                                  three(lamp.direction.x, lamp.direction.y, lamp.direction.z, lamp.edge),
                                  three(lamp.light[0], lamp.light[1], lamp.light[2], lamp.whole)};
    }
    for (std::size_t i = 0; i < shapes_.size(); i++) {
        const auto [shape, look, fit] = tyreConstants(shapes_[i]);
        constants.tyres[i] = shape;
        constants.tyreLooks[i] = look;
        constants.tyreFits[i] = fit;
    }
    for (std::size_t i = 0; i < kSunCascades; i++) {
        const SunCascade& map = scene.cascades[i];
        constants.shadowDraw[i] = map.draw;
        constants.shadowLook[i] = map.look;
        constants.shadowDepths[i] = {map.begin, map.end, map.fadeStart, 0.0F};
    }
    if (scene.shadows == SunShadows::Even)
        constants.shadowEdge = {kEvenEdge, 0.0F, 0.0F, 0.0F};
    else if (scene.shadows == SunShadows::Soft)
        constants.shadowEdge = {static_cast<float>(around_.shadow.shape().radius), 1.0F, 0.0F, 0.0F};
    target.constants[picture]->write(std::as_bytes(std::span(&constants, 1)));

    // The farthest into the picture first, as each is laid over what is there
    const auto depth = [&](const Part& part) {
        const Vec3 centre = transform(nodes_[part.node], part.centre);
        float sum = 0.0F;
        for (std::size_t i = 0; i < 3; i++)
            sum += (eye[i] - centre[i]) * axes.back[i];
        return sum;
    };
    std::ranges::stable_sort(target.seeThroughParts, [&](const Part& a, const Part& b) {
        if (model_->looks()[a.material].order != model_->looks()[b.material].order)
            return model_->looks()[a.material].order < model_->looks()[b.material].order;
        return depth(a) > depth(b);
    });
}

VkDescriptorSet ModelView::texturesOf(std::size_t material) const {
    return paint_ ? paint_->textures(material) : model_->looks()[material].textures;
}

float ModelView::shareOf(const Part& part) const {
    const auto found = shares_.find({part.node, part.piece});
    return found == shares_.end() ? 1.0F : static_cast<float>(found->second);
}

std::uint32_t ModelView::tyreOf(const Part& part) const {
    const auto found = tyres_.find({part.node, part.piece});
    return found == tyres_.end() ? kNoTyre : found->second;
}

std::uint32_t ModelView::materialOf(const Part& part) const {
    const auto found = remade_.find({part.node, part.piece});
    return found == remade_.end() ? part.material : found->second;
}

void ModelView::drawSolid(VkCommandBuffer commands, std::size_t frame) const {
    const Target::Pipelines& use = scene_.pipelines();
    draw(commands, scene_, frame, *use.solid, scene_.multisampled ? &*use.cutOut : nullptr,
         scene_.solidParts);
}

void ModelView::drawSeeThrough(VkCommandBuffer commands, std::size_t frame) const {
    draw(commands, scene_, frame, *scene_.pipelines().seeThrough, nullptr, scene_.seeThroughParts);
}

void ModelView::drawAsideSolid(VkCommandBuffer commands, std::size_t frame, std::uint32_t picture) const {
    draw(commands, *aside_, frame * kAside + picture, *aside_->pipelines().solid, nullptr,
         aside_->solidParts);
}

void ModelView::drawAsideSeeThrough(VkCommandBuffer commands, std::size_t frame,
                                    std::uint32_t picture) const {
    draw(commands, *aside_, frame * kAside + picture, *aside_->pipelines().seeThrough, nullptr,
         aside_->seeThroughParts);
}

void ModelView::drawShadow(VkCommandBuffer commands, std::size_t frame, const SunCascade& map,
                           std::size_t cascade) const {
    model_->bind(commands);
    const Pipeline* bound = nullptr;
    for (const Part& part : model_->castingParts()) {
        const Mat4& world = nodes_[part.node];
        // What follows bones may be anywhere
        if (hidden_[part.node] || shareOf(part) == 0.0F ||
            (!part.skin && !reaches(map.draw, transform(world, part.centre), part.reach * stretch(world))))
            continue;
        const ModelParts::Look& look = model_->looks()[part.material];
        const Pipeline& pipeline = look.cut ? *cutShadow_ : *shadow_;
        if (&pipeline != bound) {
            pipeline.bind(commands);
            vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline.layout(), 0, 1,
                                    &scene_.sets[frame], 0, nullptr);
            bound = &pipeline;
        }
        // The side turned away from the sun, as Three.js draws them, so that the lit side doesn't shade
        // itself. In these maps up is down compared with the picture, and so a triangle goes round the other
        // way
        vkCmdSetCullMode(commands, look.doubleSided ? VK_CULL_MODE_NONE : VK_CULL_MODE_FRONT_BIT);
        vkCmdSetFrontFace(commands,
                          part.mirrored ? VK_FRONT_FACE_COUNTER_CLOCKWISE : VK_FRONT_FACE_CLOCKWISE);
        if (const VkDescriptorSet textures = texturesOf(part.material); look.cut)
            vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline.layout(), 1, 1,
                                    &textures, 0, nullptr);
        const PartConstants constants{world,
                                      part.material,
                                      part.skin ? model_->skins()[*part.skin].first : kNoBones,
                                      part.toSkinned,
                                      0,
                                      {},
                                      static_cast<std::uint32_t>(cascade),
                                      1.0F,
                                      tyreOf(part),
                                      part.toColours};
        vkCmdPushConstants(commands, pipeline.layout(),
                           VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof constants,
                           &constants);
        vkCmdDrawIndexed(commands, part.levels[0].indexCount, 1, part.levels[0].firstIndex, part.firstVertex, 0);
    }
}

void ModelView::draw(VkCommandBuffer commands, const Target& target, std::size_t picture,
                     const Pipeline& pipeline, const Pipeline* cutOut, const std::vector<Part>& parts) const {
    pipeline.bind(commands);
    model_->bind(commands);
    vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline.layout(), 0, 1,
                            &target.sets[picture], 0, nullptr);
    const Pipeline* bound = &pipeline;
    for (const Part& part : parts) {
        // A circuit's part left out (content/circuit_model)
        const float share = shareOf(part);
        if (part.levels[0].indexCount == 0 || unseen_[part.node] || share == 0.0F)
            continue;
        // What follows bones may be anywhere
        if (const Mat4& world = nodes_[part.node];
            !part.skin &&
            !inPicture(target.toPicture, transform(world, part.centre), part.reach * stretch(world) + kWiden))
            continue;
        const std::uint32_t material = materialOf(part);
        const ModelParts::Look& look = model_->looks()[material];
        // Both have the same layout, so what was bound stays
        if (const Pipeline* wanted = cutOut != nullptr && look.coverage ? cutOut : &pipeline;
            wanted != bound) {
            wanted->bind(commands);
            bound = wanted;
        }
        vkCmdSetCullMode(commands, look.doubleSided ? VK_CULL_MODE_NONE : VK_CULL_MODE_BACK_BIT);
        vkCmdSetFrontFace(commands, part.mirrored != target.turned ? VK_FRONT_FACE_CLOCKWISE
                                                                   : VK_FRONT_FACE_COUNTER_CLOCKWISE);
        // Depth is reversed (1 near): towards the eye is up
        vkCmdSetDepthBiasEnable(commands, look.depthBias != 0.0F ? VK_TRUE : VK_FALSE);
        vkCmdSetDepthBias(commands, look.depthBias, 0.0F, look.depthBias);
        vkCmdSetDepthWriteEnable(commands, look.depthWrite ? VK_TRUE : VK_FALSE);
        const VkDescriptorSet textures = texturesOf(material);
        vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline.layout(), 1, 1, &textures,
                                0, nullptr);
        PartConstants constants{nodes_[part.node],
                                material,
                                part.skin ? model_->skins()[*part.skin].first : kNoBones,
                                part.toSkinned,
                                0,
                                {},
                                0,
                                share,
                                tyreOf(part),
                                part.toColours};
        if (const auto lit = glow_.find({part.node, part.piece}); lit != glow_.end()) {
            constants.glows = glowsThrough(lit->second.through);
            std::ranges::transform(lit->second.light, constants.glow.begin(),
                                   [](double v) { return static_cast<float>(v); });
        }
        vkCmdPushConstants(commands, pipeline.layout(),
                           VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof constants,
                           &constants);
        vkCmdDrawIndexed(commands, part.levels[0].indexCount, 1, part.levels[0].firstIndex, part.firstVertex, 0);
    }
}

} // namespace lcd
