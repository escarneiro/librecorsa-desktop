#include "render/model_parts.hpp"

#include "render/surface_maps.hpp"
#include "render/upload.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <set>
#include <span>
#include <stdexcept>
#include <utility>

namespace lcd {

namespace {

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
    /// 1 if alpha says how many of a pixel's samples are covered, where there are several; 2 for fences and
    /// the like among those
    float coverage;
    float leaf;
    /// As alphaCutoff, for its shadow
    float shadowCutoff;
    /// As alphaCutoff, for itself and its shadow, where each pixel has one sample
    float singleCutoff;
    /// SurfaceLook's tile, bumps, roughness and colour; tile 0 for no detail
    std::array<float, 4> surface;
    /// Its `whole` and `gone`, whether this is the road, and a cable's radius (m)
    std::array<float, 4> ground;
    /// The average colour of the ground's closer picture, which is the emissive one, and how wide it is (m);
    /// 0 for none
    std::array<float, 4> closer;
    /// Nothing, CarFinish's lacquer's bumps, whether it is brushed; 1 for a body, 2 for one that gets dirty, 3
    /// for glass
    std::array<float, 4> finish;
    /// The nap's colour, and whether there is one
    std::array<float, 4> nap;
    /// How much of what is around it reflects, and whether its picture says how rough and how metallic it is
    std::array<float, 4> shows;
    /// Where four of its pictures lie: PicturePlace's rows for each, and what is added after them
    std::array<float, 4> metalRoughAt;
    std::array<float, 4> specularAt;
    std::array<float, 4> coatAt;
    std::array<float, 4> plus;
    std::array<float, 4> bumpAt;
    std::array<float, 4> coatPlus;
    /// WetLook
    std::array<float, 4> wet;
};
static_assert(sizeof(MaterialConstants) == 304, "as model.glsl's Material, whose vec4 rounds its size up");
/// A cut-out's cut where its edges cover some of the samples, against its own: a pixel right at the cut would
/// be left out else, and fences and crowns come out thinner (alpha-coverage.ts)
constexpr double kCoverageCut = 0.7;
/// And its shadow's, whatever its own is: as Three.js does it
constexpr float kCoverageShadowCut = 0.5F;

static_assert(sizeof(SkinnedVertex) == 32, "as model.vert's Skinned");
static_assert(sizeof(VertexColour) == 8, "as model.vert's colours");

constexpr VkBufferUsageFlags kFilled = VK_BUFFER_USAGE_TRANSFER_DST_BIT;

/// The textures of a material, in the order of model.frag's bindings
constexpr std::size_t kTextures = 7;

std::array<std::optional<std::size_t>, kTextures> texturesOf(const Material& m) {
    return {m.baseColorTexture, m.metallicRoughnessTexture, m.normalTexture,   m.occlusionTexture,
            m.emissiveTexture,  m.specularTexture,          m.clearcoatTexture};
}

/// And its surface's detail after them
constexpr std::uint32_t kDetailBinding = kTextures;

/// And a livery's coat
constexpr std::uint32_t kCoatBinding = kDetailBinding + 1;

/// As model.frag's Coat
struct CoatConstants {
    std::array<float, 4> low;
    std::array<float, 4> high;
    std::array<float, 4> zones;
    std::array<float, 4> front;
    std::array<float, 4> wingPanel;
    std::array<float, 4> finish;
    std::array<float, 4> kind;
};

CoatConstants coatOf(const LiveryPaint::Coat& coat) {
    const auto all = [](double a, double b, double c, double d) {
        return std::array{static_cast<float>(a), static_cast<float>(b), static_cast<float>(c),
                          static_cast<float>(d)};
    };
    CoatConstants out{};
    if (const ProjectedPaint* p = coat.projection) {
        out.low = all(p->low[0], p->low[1], p->low[2], coat.wingPanel ? 1.0 : 0.0);
        out.high = all(p->high[0], p->high[1], p->high[2], coat.carbon);
        out.zones = all(p->wingRearZ, p->wingMinY, p->hoodStartZ, p->hoodMinY);
        out.front = all(p->splitterMaxY, p->splitterMinZ, p->flips ? 1.0 : 0.0, 0.0);
        if (p->wingPanel)
            out.wingPanel =
                all((*p->wingPanel)[0], (*p->wingPanel)[1], (*p->wingPanel)[2], (*p->wingPanel)[3]);
    }
    const PaintFinish& f = *coat.finish;
    out.finish = all(f.roughness, f.metallic, f.clearcoat, f.clearcoatRoughness);
    out.kind = all(coat.projection == nullptr ? 2.0
                   : coat.projection->formula ? 3.0
                                              : 1.0,
                   f.specular, f.bumps, 0.0);
    return out;
}

/// Whether each of them is a picture or numbers
constexpr std::array<TextureImage::Holds, kTextures> kHolds{
    TextureImage::Holds::Colour, TextureImage::Holds::Data,   TextureImage::Holds::Data,
    TextureImage::Holds::Data,   TextureImage::Holds::Colour, TextureImage::Holds::Data,
    TextureImage::Holds::Data};

std::array<float, 4> four(const std::array<double, 3>& v, double last) {
    return {static_cast<float>(v[0]), static_cast<float>(v[1]), static_cast<float>(v[2]),
            static_cast<float>(last)};
}

/// Which map its detail is from
SurfaceKind detailOf(const Material& m) {
    return m.road ? SurfaceKind::Asphalt : m.surface;
}

/// Once soaked: its colour against dry, 0 for what stays dry, its roughness, and 2 for what is soft, 1 for
/// what is if it is green (TRACKSIDE_WET_PARAMS)
std::array<float, 4> soaked(WetKind kind) {
    switch (kind) {
    case WetKind::None:
        break;
    case WetKind::Paint:
        return {0.8F, 0.18F, 0.0F, 0.0F};
    case WetKind::Asphalt:
        return {0.5F, 0.24F, 0.0F, 0.0F};
    case WetKind::Hard:
        return {0.62F, 0.34F, 0.0F, 0.0F};
    case WetKind::Metal:
        return {0.9F, 0.25F, 0.0F, 0.0F};
    case WetKind::Soft:
        return {0.74F, 0.62F, 2.0F, 0.0F};
    case WetKind::ByColour:
        return {0.66F, 0.34F, 1.0F, 0.0F};
    case WetKind::Other:
        return {0.82F, 0.45F, 0.0F, 0.0F};
    }
    return {};
}

/// Of the ground's closer picture
constexpr float kLeastMean = 0.02F;

std::array<float, 4> turnOf(const PicturePlace& place) {
    const auto rows = place.rows();
    return {static_cast<float>(rows[0][0]), static_cast<float>(rows[0][1]), static_cast<float>(rows[1][0]),
            static_cast<float>(rows[1][1])};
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
    out.occlusionStrength = m.bakedOcclusion ? -1.0F : static_cast<float>(m.occlusionStrength);
    out.alphaCutoff = m.alphaMode == AlphaMode::Mask ? static_cast<float>(m.alphaCutoff) : -1.0F;
    out.blend = m.alphaMode == AlphaMode::Blend ? 1.0F : 0.0F;
    out.leaf = m.leaf ? 1.0F : 0.0F;
    out.shadowCutoff = out.alphaCutoff;
    out.singleCutoff = out.alphaCutoff;
    if (m.coverage) {
        out.coverage = m.sparse ? 2.0F : 1.0F;
        out.alphaCutoff = static_cast<float>(m.alphaCutoff * kCoverageCut);
        out.shadowCutoff = kCoverageShadowCut;
    }
    if (const SurfaceKind kind = detailOf(m); kind != SurfaceKind::None) {
        const SurfaceLook& look = surfaceLook(kind);
        out.surface = {look.tile, look.bumps, look.roughness, look.colour};
        out.ground = {look.whole, look.gone, m.road ? 1.0F : 0.0F, 0.0F};
    }
    out.ground[3] = static_cast<float>(m.cable);
    const CarFinish& car = m.finish;
    if (car.surface == CarSurface::Body)
        out.finish = {0.0F, static_cast<float>(car.peel), 0.0F, car.dirties ? 2.0F : 1.0F};
    else if (car.surface == CarSurface::Glass)
        out.finish = {0.0F, 0.0F, 0.0F, 3.0F};
    if (m.leafEdges)
        out.finish[0] = 1.0F;
    if (car.woven)
        out.finish[0] = 2.0F;
    if (car.liftedMirror)
        out.finish[0] = 3.0F;
    out.finish[2] = car.brushed ? 1.0F : 0.0F;
    if (car.nap)
        out.nap = four(*car.nap, 1.0);
    out.shows = {static_cast<float>(car.reflection), m.roughnessFromTexture ? 1.0F : 0.0F,
                 m.metalnessFromTexture ? 1.0F : 0.0F, static_cast<float>(m.leafAlpha)};
    out.metalRoughAt = turnOf(m.metallicRoughnessPlace);
    out.specularAt = turnOf(m.specularPlace);
    out.coatAt = turnOf(m.clearcoatPlace);
    out.bumpAt = turnOf(m.normalPlace);
    const auto offset = [](const PicturePlace& place, std::size_t i) {
        return static_cast<float>(place.offset[i]);
    };
    out.plus = {offset(m.metallicRoughnessPlace, 0), offset(m.metallicRoughnessPlace, 1),
                offset(m.specularPlace, 0), offset(m.specularPlace, 1)};
    out.coatPlus = {offset(m.clearcoatPlace, 0), offset(m.clearcoatPlace, 1), offset(m.normalPlace, 0),
                    offset(m.normalPlace, 1)};
    out.wet = soaked(m.wet);
    if (m.groundDetail) {
        out.closer = four(m.groundDetail->mean, m.groundDetail->tile);
        // It is divided by them
        for (std::size_t i = 0; i < 3; i++)
            out.closer[i] = std::max(out.closer[i], kLeastMean);
    }
    return out;
}

/// Whether the shader has to have a car's finishes in it for this one
bool hasFinishes(const Material& m) {
    const PicturePlace& place = m.metallicRoughnessPlace;
    return m.finish.surface != CarSurface::None || m.finish.nap || m.finish.brushed ||
           m.finish.reflection != 1.0 || m.finish.woven || m.finish.liftedMirror || !m.metalnessFromTexture ||
           !m.roughnessFromTexture || m.specularTexture || m.clearcoatTexture ||
           place.rows() != PicturePlace{}.rows() || m.normalPlace.rows() != PicturePlace{}.rows();
}

struct Ball {
    Vec3 centre;
    float radius;
};

/// Around the box around them
Ball ballAround(const std::vector<Vertex>& vertices) {
    Vec3 low = vertices.front().position;
    Vec3 high = low;
    for (const Vertex& v : vertices)
        for (std::size_t i = 0; i < 3; i++) {
            low[i] = std::min(low[i], v.position[i]);
            high[i] = std::max(high[i], v.position[i]);
        }
    const Vec3 half{(high[0] - low[0]) / 2.0F, (high[1] - low[1]) / 2.0F, (high[2] - low[2]) / 2.0F};
    return {{(low[0] + high[0]) / 2.0F, (low[1] + high[1]) / 2.0F, (low[2] + high[2]) / 2.0F},
            std::hypot(half[0], half[1], half[2])};
}

/// Whether it turns things inside out, as a negative scale does
bool mirrors(const Mat4& m) {
    const float determinant = m[0] * (m[5] * m[10] - m[6] * m[9]) - m[4] * (m[1] * m[10] - m[2] * m[9]) +
                              m[8] * (m[1] * m[6] - m[2] * m[5]);
    return determinant < 0.0F;
}

} // namespace

ModelParts::ModelParts(const Device& device, const SurfaceMaps& surfaces, const Model& model,
                       const CarLevels* levels)
    : device_(device), surfaces_(surfaces) {
    Upload upload(device_);
    loadGeometry(upload, model, levels);
    loadMaterials(upload, model);
    upload.finish();
    createLooks(model);
}

void ModelParts::loadGeometry(Upload& upload, const Model& model, const CarLevels* levels) {
    // All meshes in one buffer, one after the other
    std::vector<Vertex> vertices;
    std::vector<std::uint32_t> indices;
    std::vector<SkinnedVertex> skinned;
    std::vector<VertexColour> colours;
    std::vector<std::vector<Part>> meshes;
    for (std::size_t m = 0; m < model.meshes.size(); m++) {
        const Mesh& mesh = model.meshes[m];
        std::vector<Part>& parts = meshes.emplace_back();
        for (const MeshPart& from : mesh.parts) {
            Part part{};
            part.piece = parts.size();
            const auto add = [&](const std::vector<std::uint32_t>& triangles) {
                const Part::Triangles at{static_cast<std::uint32_t>(indices.size()),
                                         static_cast<std::uint32_t>(triangles.size())};
                indices.insert(indices.end(), triangles.begin(), triangles.end());
                return at;
            };
            part.levels.fill(add(from.indices));
            if (levels != nullptr) {
                const CarLevels::Part& plainer = levels->meshes[m][part.piece];
                if (plainer.middle)
                    part.levels[1] = add(*plainer.middle);
                part.levels[2] = add(plainer.far);
            }
            part.firstVertex = static_cast<std::int32_t>(vertices.size());
            part.material = static_cast<std::uint32_t>(from.material.value_or(model.materials.size()));
            const Ball ball = ballAround(from.vertices);
            part.centre = ball.centre;
            part.reach = ball.radius;
            // As many as it has vertices, or none
            if (!from.skinned.empty()) {
                part.toSkinned = static_cast<std::int32_t>(skinned.size()) - part.firstVertex;
                part.skin = 0;
                skinned.insert(skinned.end(), from.skinned.begin(), from.skinned.end());
            }
            if (!from.colours.empty()) {
                part.toColours = static_cast<std::int32_t>(colours.size()) - part.firstVertex;
                colours.insert(colours.end(), from.colours.begin(), from.colours.end());
            }
            vertices.insert(vertices.end(), from.vertices.begin(), from.vertices.end());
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
    coloured_ = !colours.empty();
    colours.resize(std::max<std::size_t>(colours.size(), 1));
    colours_.emplace(device_, std::span(colours).size_bytes(), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | kFilled,
                     Buffer::Memory::Card);
    upload.fill(*colours_, std::as_bytes(std::span(colours)));
    std::uint32_t bones = 0;
    for (const Skin& skin : model.skins) {
        Bones& made = skins_.emplace_back(Bones{bones, skin.joints, {}});
        for (const Matrix& m : skin.toJoint)
            made.toJoint.push_back(single(m));
        bones += static_cast<std::uint32_t>(skin.joints.size());
    }
    boneCount_ = std::max(bones, 1U);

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
    for (std::size_t n = 0; n < model.nodes.size(); n++) {
        if (!model.nodes[n].mesh || hidden[n])
            continue;
        for (Part part : meshes[*model.nodes[n].mesh]) {
            part.node = n;
            part.mirrored = mirrors(rest_[n]);
            part.skin = part.skin ? model.nodes[n].skin : std::nullopt;
            const std::vector<bool>& casts = model.nodes[n].casts;
            part.casts = part.piece < casts.size() && casts[part.piece];
            part.index = static_cast<std::uint32_t>(parts_.size());
            parts_.push_back(part);
            if (part.casts && part.levels[0].indexCount > 0)
                castingParts_.push_back(part);
        }
    }
    std::ranges::stable_partition(castingParts_, [&](const Part& part) {
        return part.material >= model.materials.size() ||
               model.materials[part.material].alphaMode != AlphaMode::Mask;
    });
}

void ModelParts::loadMaterials(Upload& upload, const Model& model) {
    finishes_ = std::ranges::any_of(model.materials, hasFinishes);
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
    bare_.emplace(device_, sizeof(CoatConstants), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, Buffer::Memory::Shared);
    const CoatConstants none{};
    bare_->write(std::as_bytes(std::span(&none, 1)));
    white_.emplace(device_, upload, Image{1, 1, {255, 255, 255, 255}}, Texture{},
                   TextureImage::Holds::Colour);
}

void ModelParts::createLooks(const Model& model) {
    constexpr VkDescriptorType texture = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    const auto looks = static_cast<std::uint32_t>(model.materials.size() + 1);
    const std::array sizes{VkDescriptorPoolSize{texture, looks * (static_cast<std::uint32_t>(kTextures) + 1)},
                           VkDescriptorPoolSize{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, looks}};
    descriptors_.emplace(device_, looks, sizes);
    std::array<VkDescriptorSetLayoutBinding, kTextures + 2> bindings{};
    for (std::uint32_t i = 0; i < bindings.size(); i++)
        bindings[i] = {i, i == kCoatBinding ? VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER : texture, 1,
                       VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
    textureLayout_ = descriptors_->layout(bindings);
    for (std::size_t i = 0; i <= model.materials.size(); i++) {
        const Material m = i < model.materials.size() ? model.materials[i] : Material{};
        Pictures& pictures = pictures_.emplace_back();
        pictures.detail = detailOf(m);
        const auto used = texturesOf(m);
        for (std::size_t t = 0; t < kTextures; t++) {
            const auto& from = kHolds[t] == TextureImage::Holds::Colour ? textures_ : dataTextures_;
            pictures.textures[t] = used[t] ? from[*used[t]].get() : &*white_;
        }
        const VkDescriptorSet set = descriptors_->allocate(textureLayout_);
        looks_.push_back({set, m.doubleSided, static_cast<float>(m.depthBias), m.depthWrite,
                          m.alphaMode == AlphaMode::Mask, m.coverage, m.coverage && m.sparse,
                          m.alphaMode == AlphaMode::Blend, i < model.materials.size() ? m.drawOrder : 0});
        writeTextures(*descriptors_, set, i, {});
    }
}

void ModelParts::writeTextures(const Descriptors& descriptors, VkDescriptorSet set, std::size_t material,
                               const Repaint& repaint) const {
    constexpr VkDescriptorType texture = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    std::array<const TextureImage*, kTextures> textures = pictures_[material].textures;
    if (repaint.colour != nullptr)
        textures[0] = repaint.colour;
    if (repaint.finish != nullptr)
        textures[1] = textures[6] = repaint.finish;
    for (std::uint32_t t = 0; t < kTextures; t++)
        descriptors.write(set, t, texture, textures[t]->descriptor());
    descriptors.write(set, kCoatBinding, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,
                      VkDescriptorBufferInfo{(repaint.coat != nullptr ? *repaint.coat : *bare_).handle(), 0,
                                             VK_WHOLE_SIZE});
    descriptors.write(set, kDetailBinding, texture, surfaces_.descriptor(pictures_[material].detail));
}

void ModelParts::bind(VkCommandBuffer commands) const {
    const VkBuffer vertices = vertices_->handle();
    constexpr VkDeviceSize start = 0;
    vkCmdBindVertexBuffers(commands, 0, 1, &vertices, &start);
    vkCmdBindIndexBuffer(commands, indices_->handle(), 0, VK_INDEX_TYPE_UINT32);
}

ModelParts::Paint::Paint(const Device& device, const ModelParts& of, const LiveryPaint& paint) {
    for (const Look& look : of.looks_)
        sets_.push_back(look.textures);
    std::map<std::size_t, const LiveryPaint::Coat*> coats;
    std::set<std::size_t> numbers;
    for (const LiveryPaint::Coat& coat : paint.coats) {
        coats.insert_or_assign(coat.material, &coat);
        if (coat.finishImage)
            numbers.insert(*coat.finishImage);
    }
    if (coats.empty())
        return;
    Upload upload(device);
    // As the web's: repeating, smooth, with smaller copies. (An atlas is never read past its edges.)
    for (std::size_t i = 0; i < paint.images.size(); i++)
        images_.push_back(std::make_unique<TextureImage>(device, upload, paint.images[i], Texture{},
                                                         numbers.contains(i) ? TextureImage::Holds::Data
                                                                             : TextureImage::Holds::Colour));
    upload.finish();
    const auto count = static_cast<std::uint32_t>(coats.size());
    const std::array sizes{VkDescriptorPoolSize{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
                                                count * (static_cast<std::uint32_t>(kTextures) + 1)},
                           VkDescriptorPoolSize{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, count}};
    descriptors_.emplace(device, count, sizes);
    for (const auto& [material, coat] : coats) {
        Repaint repaint{.colour = images_.at(coat->image).get()};
        if (coat->finish) {
            const Buffer& made = *coats_.emplace_back(std::make_unique<Buffer>(
                device, sizeof(CoatConstants), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, Buffer::Memory::Shared));
            const CoatConstants constants = coatOf(*coat);
            coats_.back()->write(std::as_bytes(std::span(&constants, 1)));
            repaint.coat = &made;
            // A paint map's finish takes the place of the material's own; without a picture it is the same
            // all over
            if (coat->projection == nullptr)
                repaint.finish = coat->finishImage ? images_.at(*coat->finishImage).get() : &*of.white_;
        }
        VkDescriptorSet& set = sets_.at(material);
        set = descriptors_->allocate(of.textureLayout_);
        of.writeTextures(*descriptors_, set, material, repaint);
    }
}

void ModelParts::setPicture(std::size_t texture, Image picture) {
    const std::unique_ptr<TextureImage>& at = textures_.at(texture);
    if (!at || picture.packing != Image::Packing::Rgba || picture.pixels.size() != at->bytes())
        throw std::logic_error("This isn't a picture for that texture");
    renewed_.insert_or_assign(texture, std::move(picture));
}

void ModelParts::renewPictures(VkCommandBuffer commands, std::size_t frame) {
    staged_[frame].clear();
    for (const auto& [texture, picture] : renewed_) {
        auto pixels = std::make_unique<Buffer>(device_, picture.pixels.size(), VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                                               Buffer::Memory::Shared);
        pixels->write(std::as_bytes(std::span(picture.pixels)));
        textures_[texture]->replace(commands, pixels->handle());
        staged_[frame].push_back(std::move(pixels));
    }
    renewed_.clear();
}

} // namespace lcd
