#include "render/model_view.hpp"

#include "render/scene_format.hpp"

#include <algorithm>
#include <cstddef>
#include <limits>
#include <stdexcept>
#include <utility>

namespace lcd {

namespace {

#include "shaders/model.frag.h"
#include "shaders/model.vert.h"

// These three are as in model.glsl

struct FrameConstants {
    Mat4 viewProjection;
    std::array<float, 4> right;
    std::array<float, 4> up;
    std::array<float, 4> back;
    std::array<float, 4> eye;
    Daylight daylight;
};

struct MaterialConstants {
    std::array<float, 4> baseColour;
    std::array<float, 4> emissive;
    /// A non-metal's reflection: its colour, and how much of it
    std::array<float, 4> specular;
    float metallic;
    float roughness;
    float clearcoat;
    float clearcoatRoughness;
    /// 0 for materials without a normal map
    float normalScale;
    float occlusionStrength;
    /// Less alpha than this is a hole; negative for materials without any
    float alphaCutoff;
    /// Whether alpha shows what is behind
    float blend;
};

struct PartConstants {
    Mat4 world;
    std::uint32_t material;
    std::uint32_t firstBone;
    std::int32_t toSkinned;
    std::uint32_t glows;
    std::array<float, 3> glow;
    float unused;
};
static_assert(offsetof(PartConstants, glow) == 80 && sizeof(PartConstants) <= 128, "as model.glsl's, and what every card takes");
constexpr std::uint32_t kNoBones = 0xFFFFFFFF;
static_assert(sizeof(SkinnedVertex) == 32, "as model.vert's Skinned");

constexpr std::array<VkVertexInputAttributeDescription, 3> kVertexAttributes{{
    {0, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(Vertex, position)},
    {1, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(Vertex, normal)},
    {2, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(Vertex, uv)},
}};

constexpr VkBufferUsageFlags kFilled = VK_BUFFER_USAGE_TRANSFER_DST_BIT;

/// The textures of a material, in the order of model.frag's bindings
constexpr std::size_t kTextures = 5;

std::array<std::optional<std::size_t>, kTextures> texturesOf(const Material& m) {
    return {m.baseColorTexture, m.metallicRoughnessTexture, m.normalTexture, m.occlusionTexture,
            m.emissiveTexture};
}

/// Whether each of them is a picture or numbers
constexpr std::array<TextureImage::Holds, kTextures> kHolds{
    TextureImage::Holds::Colour, TextureImage::Holds::Data, TextureImage::Holds::Data,
    TextureImage::Holds::Data, TextureImage::Holds::Colour};

std::array<float, 4> four(const std::array<double, 3>& v, double last) {
    return {static_cast<float>(v[0]), static_cast<float>(v[1]), static_cast<float>(v[2]),
            static_cast<float>(last)};
}

std::array<float, 4> four(const Vec3& v) {
    return {v[0], v[1], v[2], 0.0F};
}

MaterialConstants constantsOf(const Material& m) {
    MaterialConstants out{};
    std::ranges::transform(m.baseColor, out.baseColour.begin(),
                           [](double v) { return static_cast<float>(v); });
    out.emissive = four(m.emissive, 0.0);
    out.specular = four(m.specularColor, m.specular);
    out.metallic = static_cast<float>(m.metallic);
    out.roughness = static_cast<float>(m.roughness);
    out.clearcoat = static_cast<float>(std::clamp(m.clearcoat, 0.0, 1.0));
    out.clearcoatRoughness = static_cast<float>(m.clearcoatRoughness);
    out.normalScale = m.normalTexture ? static_cast<float>(m.normalScale) : 0.0F;
    out.occlusionStrength = static_cast<float>(m.occlusionStrength);
    out.alphaCutoff = m.alphaMode == AlphaMode::Mask ? static_cast<float>(m.alphaCutoff) : -1.0F;
    out.blend = m.alphaMode == AlphaMode::Blend ? 1.0F : 0.0F;
    return out;
}

Vec3 transform(const Mat4& m, const Vec3& p) {
    Vec3 out{};
    for (std::size_t row = 0; row < 3; row++)
        out[row] = m[row] * p[0] + m[4 + row] * p[1] + m[8 + row] * p[2] + m[12 + row];
    return out;
}

/// First `b`, then `a`
Mat4 multiplied(const Mat4& a, const Mat4& b) {
    Mat4 out{};
    for (std::size_t column = 0; column < 16; column += 4)
        for (std::size_t row = 0; row < 4; row++)
            for (std::size_t i = 0; i < 4; i++)
                out[column + row] += a[4 * i + row] * b[column + i];
    return out;
}

/// The middle of the box around them
Vec3 centreOf(const std::vector<Vertex>& vertices) {
    Vec3 low = vertices.front().position;
    Vec3 high = low;
    for (const Vertex& v : vertices)
        for (std::size_t i = 0; i < 3; i++) {
            low[i] = std::min(low[i], v.position[i]);
            high[i] = std::max(high[i], v.position[i]);
        }
    return {(low[0] + high[0]) / 2.0F, (low[1] + high[1]) / 2.0F, (low[2] + high[2]) / 2.0F};
}

/// Whether it turns things inside out, as a negative scale does
bool mirrors(const Mat4& m) {
    const float determinant = m[0] * (m[5] * m[10] - m[6] * m[9]) - m[4] * (m[1] * m[10] - m[2] * m[9]) +
                              m[8] * (m[1] * m[6] - m[2] * m[5]);
    return determinant < 0.0F;
}

} // namespace

ModelView::ModelView(const Device& device, const Environment& environment, const Model& model,
                     std::size_t framesInFlight)
    : device_(device) {
    Upload upload(device_);
    loadGeometry(upload, model);
    loadMaterials(upload, model);
    upload.finish();
    createDescriptors(environment, model, framesInFlight);
    createPipelines();
}

void ModelView::loadGeometry(Upload& upload, const Model& model) {
    // All meshes in one buffer, one after the other
    std::vector<Vertex> vertices;
    std::vector<std::uint32_t> indices;
    std::vector<SkinnedVertex> skinned;
    std::vector<std::vector<Part>> meshes;
    for (const Mesh& mesh : model.meshes) {
        std::vector<Part>& parts = meshes.emplace_back();
        for (const MeshPart& from : mesh.parts) {
            Part part{};
            part.piece = parts.size();
            part.firstIndex = static_cast<std::uint32_t>(indices.size());
            part.indexCount = static_cast<std::uint32_t>(from.indices.size());
            part.firstVertex = static_cast<std::int32_t>(vertices.size());
            part.material = static_cast<std::uint32_t>(from.material.value_or(model.materials.size()));
            part.centre = centreOf(from.vertices);
            // As many as it has vertices, or none
            if (!from.skinned.empty()) {
                part.toSkinned = static_cast<std::int32_t>(skinned.size()) - part.firstVertex;
                part.skin = 0;
                skinned.insert(skinned.end(), from.skinned.begin(), from.skinned.end());
            }
            vertices.insert(vertices.end(), from.vertices.begin(), from.vertices.end());
            indices.insert(indices.end(), from.indices.begin(), from.indices.end());
            parts.push_back(part);
        }
    }
    if (indices.empty())
        throw std::runtime_error("The model has nothing to draw");
    if (vertices.size() > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max()))
        throw std::runtime_error("The model is too large");
    vertices_.emplace(device_, std::span(vertices).size_bytes(), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | kFilled,
                      Buffer::Memory::Card);
    upload.fill(*vertices_, std::as_bytes(std::span(vertices)));
    indices_.emplace(device_, std::span(indices).size_bytes(), VK_BUFFER_USAGE_INDEX_BUFFER_BIT | kFilled,
                     Buffer::Memory::Card);
    upload.fill(*indices_, std::as_bytes(std::span(indices)));

    // A buffer has to have something in it
    skinned.resize(std::max<std::size_t>(skinned.size(), 1));
    skinned_.emplace(device_, std::span(skinned).size_bytes(), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | kFilled,
                     Buffer::Memory::Card);
    upload.fill(*skinned_, std::as_bytes(std::span(skinned)));
    std::uint32_t bones = 0;
    for (const Skin& skin : model.skins) {
        Bones& made = skins_.emplace_back(Bones{bones, skin.joints, {}});
        for (const Matrix& m : skin.toJoint)
            made.toJoint.push_back(single(m));
        bones += static_cast<std::uint32_t>(skin.joints.size());
    }
    boneMatrices_.resize(std::max(bones, 1U));

    for (const Matrix& world : model.worldMatrices())
        rest_.push_back(single(world));
    // A hidden node hides what hangs from it
    std::vector<bool> hidden(model.nodes.size(), false);
    const auto isHidden = [&](std::size_t n) {
        for (std::optional<std::size_t> at = n; at; at = model.nodes[*at].parent)
            if (model.nodes[*at].hidden)
                return true;
        return false;
    };
    for (std::size_t n = 0; n < model.nodes.size(); n++)
        hidden[n] = isHidden(n);
    for (const Material& m : model.materials)
        orders_.push_back(m.drawOrder);
    orders_.push_back(0);
    for (std::size_t n = 0; n < model.nodes.size(); n++) {
        if (!model.nodes[n].mesh || hidden[n])
            continue;
        for (Part part : meshes[*model.nodes[n].mesh]) {
            part.node = n;
            part.mirrored = mirrors(rest_[n]);
            part.skin = part.skin ? model.nodes[n].skin : std::nullopt;
            const bool blend = part.material < model.materials.size() &&
                               model.materials[part.material].alphaMode == AlphaMode::Blend;
            (blend ? seeThroughParts_ : solidParts_).push_back(part);
        }
    }
    // Lower orders first, as Three.js draws them
    std::ranges::stable_sort(solidParts_, {}, [this](const Part& part) { return orders_[part.material]; });
}

void ModelView::loadMaterials(Upload& upload, const Model& model) {
    std::vector<MaterialConstants> constants;
    textures_.resize(model.textures.size());
    dataTextures_.resize(model.textures.size());
    for (const Material& m : model.materials) {
        constants.push_back(constantsOf(m));
        const auto used = texturesOf(m);
        for (std::size_t i = 0; i < kTextures; i++) {
            if (!used[i])
                continue;
            auto& made = (kHolds[i] == TextureImage::Holds::Colour ? textures_ : dataTextures_)[*used[i]];
            const Texture& texture = model.textures[*used[i]];
            if (!made)
                made = std::make_unique<TextureImage>(device_, upload, model.images[texture.image], texture,
                                                      kHolds[i]);
        }
    }
    constants.push_back(constantsOf(Material{}));
    materials_.emplace(device_, std::span(constants).size_bytes(),
                       VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | kFilled, Buffer::Memory::Card);
    upload.fill(*materials_, std::as_bytes(std::span(constants)));
    white_.emplace(device_, upload, Image{1, 1, {255, 255, 255, 255}}, Texture{},
                   TextureImage::Holds::Colour);
}

void ModelView::createDescriptors(const Environment& environment, const Model& model,
                                  std::size_t framesInFlight) {
    constexpr VkShaderStageFlags fragment = VK_SHADER_STAGE_FRAGMENT_BIT;
    constexpr VkDescriptorType uniform = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
    constexpr VkDescriptorType storage = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    constexpr VkDescriptorType texture = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    const auto frames = static_cast<std::uint32_t>(framesInFlight);
    const auto looks = static_cast<std::uint32_t>(model.materials.size() + 1);
    const std::array sizes{
        VkDescriptorPoolSize{uniform, frames}, VkDescriptorPoolSize{storage, frames * 3},
        VkDescriptorPoolSize{texture, frames * 2 + looks * static_cast<std::uint32_t>(kTextures)}};
    descriptors_.emplace(device_, frames + looks, sizes);

    const std::array frameBindings{
        VkDescriptorSetLayoutBinding{0, uniform, 1, VK_SHADER_STAGE_VERTEX_BIT | fragment, nullptr},
        VkDescriptorSetLayoutBinding{1, storage, 1, fragment, nullptr},
        VkDescriptorSetLayoutBinding{2, texture, 1, fragment, nullptr},
        VkDescriptorSetLayoutBinding{3, texture, 1, fragment, nullptr},
        VkDescriptorSetLayoutBinding{4, storage, 1, VK_SHADER_STAGE_VERTEX_BIT, nullptr},
        VkDescriptorSetLayoutBinding{5, storage, 1, VK_SHADER_STAGE_VERTEX_BIT, nullptr}};
    frameLayout_ = descriptors_->layout(frameBindings);
    std::array<VkDescriptorSetLayoutBinding, kTextures> textureBindings{};
    for (std::uint32_t i = 0; i < kTextures; i++)
        textureBindings[i] = {i, texture, 1, fragment, nullptr};
    textureLayout_ = descriptors_->layout(textureBindings);

    staged_.resize(framesInFlight);
    for (std::size_t i = 0; i < framesInFlight; i++) {
        frameConstants_.push_back(std::make_unique<Buffer>(
            device_, sizeof(FrameConstants), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, Buffer::Memory::Shared));
        const VkDescriptorSet set = frameSets_.emplace_back(descriptors_->allocate(frameLayout_));
        descriptors_->write(set, 0, uniform,
                            VkDescriptorBufferInfo{frameConstants_.back()->handle(), 0, VK_WHOLE_SIZE});
        descriptors_->write(set, 1, storage, VkDescriptorBufferInfo{materials_->handle(), 0, VK_WHOLE_SIZE});
        descriptors_->write(set, 2, texture, environment.surroundings());
        descriptors_->write(set, 3, texture, environment.reflectionTable());
        bones_.push_back(std::make_unique<Buffer>(device_, std::span(boneMatrices_).size_bytes(),
                                                  VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, Buffer::Memory::Shared));
        descriptors_->write(set, 4, storage, VkDescriptorBufferInfo{skinned_->handle(), 0, VK_WHOLE_SIZE});
        descriptors_->write(set, 5, storage, VkDescriptorBufferInfo{bones_.back()->handle(), 0, VK_WHOLE_SIZE});
    }
    for (std::size_t i = 0; i <= model.materials.size(); i++) {
        const Material m = i < model.materials.size() ? model.materials[i] : Material{};
        const VkDescriptorSet set = descriptors_->allocate(textureLayout_);
        const auto used = texturesOf(m);
        for (std::uint32_t t = 0; t < kTextures; t++) {
            const auto& from = kHolds[t] == TextureImage::Holds::Colour ? textures_ : dataTextures_;
            descriptors_->write(set, t, texture, (used[t] ? *from[*used[t]] : *white_).descriptor());
        }
        ownColours_.push_back(m.baseColorTexture ? textures_[*m.baseColorTexture].get() : &*white_);
        looks_.push_back({set, m.doubleSided, static_cast<float>(m.depthBias), m.depthWrite});
    }
}

void ModelView::setPaint(const LiveryPaint& paint) {
    if (paint.coats.empty() && paint_.empty())
        return;
    std::vector<std::unique_ptr<TextureImage>> next;
    Upload upload(device_);
    // As the web's: repeating, smooth, with smaller copies
    for (const Image& image : paint.images)
        next.push_back(std::make_unique<TextureImage>(device_, upload, image, Texture{}, TextureImage::Holds::Colour));
    upload.finish();
    // The frames in flight may still read the last ones
    device_.waitIdle();
    std::vector<const TextureImage*> colours = ownColours_;
    for (const LiveryPaint::Coat& coat : paint.coats)
        colours.at(coat.material) = next.at(coat.image).get();
    for (std::size_t i = 0; i < colours.size(); i++)
        descriptors_->write(looks_[i].textures, 0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, colours[i]->descriptor());
    paint_ = std::move(next);
}

void ModelView::setPicture(std::size_t texture, Image picture) {
    const std::unique_ptr<TextureImage>& at = textures_.at(texture);
    if (!at || picture.packing != Image::Packing::Rgba || picture.pixels.size() != at->bytes())
        throw std::logic_error("This isn't a picture for that texture");
    renewed_.insert_or_assign(texture, std::move(picture));
}

void ModelView::renewPictures(VkCommandBuffer commands, std::size_t frame) {
    staged_.at(frame).clear();
    for (const auto& [texture, picture] : renewed_) {
        auto pixels = std::make_unique<Buffer>(device_, picture.pixels.size(), VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                                               Buffer::Memory::Shared);
        pixels->write(std::as_bytes(std::span(picture.pixels)));
        textures_[texture]->replace(commands, pixels->handle());
        staged_[frame].push_back(std::move(pixels));
    }
    renewed_.clear();
}

void ModelView::createPipelines() {
    const std::array layouts{frameLayout_, textureLayout_};
    PipelineOptions options;
    options.vertex = model_vert;
    options.fragment = model_frag;
    options.colourFormat = kSceneFormat;
    options.samples = kSceneSamples;
    options.vertexBytes = sizeof(Vertex);
    options.vertexAttributes = kVertexAttributes;
    options.depthTest = true;
    options.depthWrite = true;
    options.pushConstantBytes = sizeof(PartConstants);
    options.pushConstantStages = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
    options.descriptors = layouts;
    options.depthSetWhileDrawing = true;
    solid_.emplace(device_, options);
    // Glass hides nothing, so that what is behind it can still be drawn
    options.depthWrite = false;
    options.blend = true;
    seeThrough_.emplace(device_, options);
}

void ModelView::prepare(std::size_t frame, std::span<const Mat4> nodes, std::span<const std::size_t> hidden,
                        std::span<const PartGlow> glowing, const Camera& camera, const Daylight& daylight, float aspect) {
    if (!nodes.empty() && nodes.size() != rest_.size())
        throw std::logic_error("These aren't the model's nodes");
    const std::span<const Mat4> from = nodes.empty() ? std::span<const Mat4>(rest_) : nodes;
    nodes_.assign(from.begin(), from.end());
    hidden_.assign(nodes_.size(), false);
    for (const std::size_t node : hidden)
        hidden_.at(node) = true;
    glow_.clear();
    for (const PartGlow& part : glowing)
        glow_[{part.node, part.part}] = part;
    if (!skins_.empty()) {
        for (const Bones& skin : skins_)
            for (std::size_t i = 0; i < skin.joints.size(); i++)
                boneMatrices_[skin.first + i] = multiplied(nodes_[skin.joints[i]], skin.toJoint[i]);
        bones_[frame]->write(std::as_bytes(std::span(boneMatrices_)));
    }
    const Camera::Axes& axes = camera.axes;
    const Vec3 eye = camera.position;
    const FrameConstants constants{
        camera.viewProjection(aspect), four(axes.right), four(axes.up), four(axes.back), four(eye), daylight};
    frameConstants_[frame]->write(std::as_bytes(std::span(&constants, 1)));

    // The farthest first, as each is laid over what is there
    const auto distance = [&](const Part& part) {
        const Vec3 centre = transform(nodes_[part.node], part.centre);
        float sum = 0.0F;
        for (std::size_t i = 0; i < 3; i++)
            sum += (centre[i] - eye[i]) * (centre[i] - eye[i]);
        return sum;
    };
    std::ranges::stable_sort(seeThroughParts_, [&](const Part& a, const Part& b) {
        if (orders_[a.material] != orders_[b.material])
            return orders_[a.material] < orders_[b.material];
        return distance(a) > distance(b);
    });
}

void ModelView::drawSolid(VkCommandBuffer commands, std::size_t frame) const {
    draw(commands, frame, *solid_, solidParts_, true);
}

void ModelView::drawSeeThrough(VkCommandBuffer commands, std::size_t frame) const {
    draw(commands, frame, *seeThrough_, seeThroughParts_, false);
}

void ModelView::draw(VkCommandBuffer commands, std::size_t frame, const Pipeline& pipeline,
                     const std::vector<Part>& parts, bool writesDepth) const {
    const VkBuffer vertices = vertices_->handle();
    constexpr VkDeviceSize start = 0;
    pipeline.bind(commands);
    vkCmdBindVertexBuffers(commands, 0, 1, &vertices, &start);
    vkCmdBindIndexBuffer(commands, indices_->handle(), 0, VK_INDEX_TYPE_UINT32);
    vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline.layout(), 0, 1,
                            &frameSets_[frame], 0, nullptr);
    for (const Part& part : parts) {
        // A circuit's part left out (content/circuit_model)
        if (part.indexCount == 0 || hidden_[part.node])
            continue;
        const Look& look = looks_[part.material];
        vkCmdSetCullMode(commands, look.doubleSided ? VK_CULL_MODE_NONE : VK_CULL_MODE_BACK_BIT);
        vkCmdSetFrontFace(commands,
                          part.mirrored ? VK_FRONT_FACE_CLOCKWISE : VK_FRONT_FACE_COUNTER_CLOCKWISE);
        // Depth is reversed (1 near): towards the eye is up
        vkCmdSetDepthBiasEnable(commands, look.depthBias != 0.0F ? VK_TRUE : VK_FALSE);
        vkCmdSetDepthBias(commands, look.depthBias, 0.0F, look.depthBias);
        vkCmdSetDepthWriteEnable(commands, writesDepth && look.depthWrite ? VK_TRUE : VK_FALSE);
        vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline.layout(), 1, 1,
                                &look.textures, 0, nullptr);
        PartConstants constants{nodes_[part.node], part.material, part.skin ? skins_[*part.skin].first : kNoBones,
                                part.toSkinned, 0, {}, 0.0F};
        if (const auto lit = glow_.find({part.node, part.piece}); lit != glow_.end()) {
            switch (lit->second.through) {
            case PartGlow::Through::Emissive:
                constants.glows = 1;
                break;
            case PartGlow::Through::Colour:
                constants.glows = 2;
                break;
            case PartGlow::Through::Nothing:
                constants.glows = 3;
                break;
            case PartGlow::Through::Unlit:
                constants.glows = 4;
            }
            std::ranges::transform(lit->second.light, constants.glow.begin(),
                                   [](double v) { return static_cast<float>(v); });
        }
        vkCmdPushConstants(commands, pipeline.layout(),
                           VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof constants,
                           &constants);
        vkCmdDrawIndexed(commands, part.indexCount, 1, part.firstIndex, part.firstVertex, 0);
    }
}

} // namespace lcd
