#include "render/model_view.hpp"

#include "render/scene_format.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <future>
#include <limits>
#include <stdexcept>
#include <utility>

namespace lcd {

namespace {

#include "shaders/model.frag.h"
#include "shaders/model.vert.h"
#include "shaders/shadow.frag.h"
#include "shaders/shadow.vert.h"

// These four are as in model.glsl

/// TyreShape there and in content/
using TyreConstants = std::array<std::array<float, 4>, 10>;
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
    /// How dirty the car is, how wet and how fast, and whether a car's surfaces have their detail
    std::array<float, 4> carGrime;
    std::array<float, 4> carGround;
    /// DryCabin
    std::array<float, 4> dryGlass;
    std::array<float, 4> dryDoors;
    std::array<TyreConstants, kTyres> tyres;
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
    /// CarFinish's flakes, lacquer's bumps, whether it is brushed; 1 for a body, 2 for one that gets dirty, 3
    /// for glass
    std::array<float, 4> finish;
    /// The nap's colour, and whether there is one
    std::array<float, 4> nap;
    /// How much of what is around it reflects, and whether its picture says how rough and how metallic it is
    std::array<float, 4> shows;
    /// Where three of its pictures lie: PicturePlace's rows for each, and what is added after them
    std::array<float, 4> metalRoughAt;
    std::array<float, 4> specularAt;
    std::array<float, 4> coatAt;
    std::array<float, 4> plus;
    std::array<float, 4> coatPlus;
    /// WetLook
    std::array<float, 4> wet;
};
static_assert(sizeof(MaterialConstants) == 288, "as model.glsl's Material, whose vec4 rounds its size up");
/// A cut-out's cut where its edges cover some of the samples, against its own: a pixel right at the cut would
/// be left out else, and fences and crowns come out thinner (alpha-coverage.ts)
constexpr double kCoverageCut = 0.7;
/// And its shadow's, whatever its own is: as Three.js does it
constexpr float kCoverageShadowCut = 0.5F;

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
};
static_assert(offsetof(PartConstants, glow) == 80 && sizeof(PartConstants) <= 128, "as model.glsl's, and what every card takes");
constexpr std::uint32_t kNoBones = 0xFFFFFFFF;
constexpr std::uint32_t kNoTyre = 0xFFFFFFFF;
static_assert(sizeof(SkinnedVertex) == 32, "as model.vert's Skinned");

constexpr std::array<VkVertexInputAttributeDescription, 3> kVertexAttributes{{
    {0, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(Vertex, position)},
    {1, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(Vertex, normal)},
    {2, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(Vertex, uv)},
}};

/// Without the direction it faces
constexpr std::array<VkVertexInputAttributeDescription, 2> kShadowAttributes{kVertexAttributes[0],
                                                                             kVertexAttributes[2]};

constexpr VkBufferUsageFlags kFilled = VK_BUFFER_USAGE_TRANSFER_DST_BIT;

/// The textures of a material, in the order of model.frag's bindings
constexpr std::size_t kTextures = 7;

std::array<std::optional<std::size_t>, kTextures> texturesOf(const Material& m) {
    return {m.baseColorTexture, m.metallicRoughnessTexture, m.normalTexture,   m.occlusionTexture,
            m.emissiveTexture,  m.specularTexture,          m.clearcoatTexture};
}

/// And its surface's detail after them
constexpr std::uint32_t kDetailBinding = kTextures;

/// Whether each of them is a picture or numbers
constexpr std::array<TextureImage::Holds, kTextures> kHolds{
    TextureImage::Holds::Colour, TextureImage::Holds::Data,   TextureImage::Holds::Data,
    TextureImage::Holds::Data,   TextureImage::Holds::Colour, TextureImage::Holds::Data,
    TextureImage::Holds::Data};

std::array<float, 4> four(const std::array<double, 3>& v, double last) {
    return {static_cast<float>(v[0]), static_cast<float>(v[1]), static_cast<float>(v[2]),
            static_cast<float>(last)};
}

std::array<float, 4> four(const Vec3& v) {
    return {v[0], v[1], v[2], 0.0F};
}

TyreConstants constantsOf(const TyreShape& shape) {
    const std::array all{shape.turn,        shape.section,     shape.lean,       shape.road,
                         shape.acrossBelow, shape.acrossAbove, shape.acrossEnds, shape.alongBelow,
                         shape.alongAbove,  shape.alongEnds};
    TyreConstants out{};
    for (std::size_t i = 0; i < all.size(); i++)
        std::ranges::transform(all[i], out[i].begin(), [](double v) { return static_cast<float>(v); });
    return out;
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

std::array<float, 4> four(const Vector3& v, double last) {
    return four(std::array{v.x, v.y, v.z}, last);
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
    out.occlusionStrength = static_cast<float>(m.occlusionStrength);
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
        out.finish = {static_cast<float>(car.flake), static_cast<float>(car.peel), 0.0F,
                      car.dirties ? 2.0F : 1.0F};
    else if (car.surface == CarSurface::Glass)
        out.finish = {0.0F, 0.0F, 0.0F, 3.0F};
    out.finish[2] = car.brushed ? 1.0F : 0.0F;
    if (car.nap)
        out.nap = four(*car.nap, 1.0);
    out.shows = {static_cast<float>(car.reflection), m.roughnessFromTexture ? 1.0F : 0.0F,
                 m.metalnessFromTexture ? 1.0F : 0.0F, 0.0F};
    out.metalRoughAt = turnOf(m.metallicRoughnessPlace);
    out.specularAt = turnOf(m.specularPlace);
    out.coatAt = turnOf(m.clearcoatPlace);
    const auto offset = [](const PicturePlace& place, std::size_t i) {
        return static_cast<float>(place.offset[i]);
    };
    out.plus = {offset(m.metallicRoughnessPlace, 0), offset(m.metallicRoughnessPlace, 1),
                offset(m.specularPlace, 0), offset(m.specularPlace, 1)};
    out.coatPlus = {offset(m.clearcoatPlace, 0), offset(m.clearcoatPlace, 1), 0.0F, 0.0F};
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
           m.finish.reflection != 1.0 || !m.metalnessFromTexture || !m.roughnessFromTexture ||
           m.specularTexture || m.clearcoatTexture || place.rows() != PicturePlace{}.rows();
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

/// The most that it makes anything longer, at least
float stretch(const Mat4& m) {
    float most = 0.0F;
    for (std::size_t axis = 0; axis < 12; axis += 4)
        most = std::max(most, m[axis] * m[axis] + m[axis + 1] * m[axis + 1] + m[axis + 2] * m[axis + 2]);
    return std::sqrt(most);
}

/// Whether some of a ball may be in the map: it is as wide as clip space, and nothing past its floor is
/// wanted
bool reaches(const Mat4& map, const Vec3& centre, float radius) {
    for (std::size_t axis = 0; axis < 3; axis++) {
        const float at =
            map[axis] * centre[0] + map[4 + axis] * centre[1] + map[8 + axis] * centre[2] + map[12 + axis];
        const float off = radius * std::hypot(map[axis], map[4 + axis], map[8 + axis]);
        if (at + off < (axis == 2 ? 0.0F : -1.0F) || at - off > 1.0F)
            return false;
    }
    return true;
}

/// A cable far away is drawn wider than it is (model.vert), by less than this (m)
constexpr float kWiden = 2.0F;

/// Whether some of a ball may be in a picture
/// @param map from the world to clip space
bool inPicture(const Mat4& map, const Vec3& centre, float radius) {
    // How far inside it is of a plane that two rows add up to
    const auto outside = [&](std::size_t axis, float sign) {
        std::array<float, 4> plane{};
        for (std::size_t i = 0; i < 4; i++)
            plane[i] = (axis == 2 ? 0.0F : map[4 * i + 3]) + sign * map[4 * i + axis];
        return plane[0] * centre[0] + plane[1] * centre[1] + plane[2] * centre[2] + plane[3] <
               -radius * std::hypot(plane[0], plane[1], plane[2]);
    };
    return !outside(0, 1.0F) && !outside(0, -1.0F) && !outside(1, 1.0F) && !outside(1, -1.0F) &&
           !outside(2, 1.0F);
}

/// Whether a camera shows the world as a mirror does
bool isTurned(const Camera::Axes& axes) {
    const auto& [r, u, b] = axes;
    return (r[1] * u[2] - r[2] * u[1]) * b[0] + (r[2] * u[0] - r[0] * u[2]) * b[1] +
               (r[0] * u[1] - r[1] * u[0]) * b[2] <
           0.0F;
}

/// Whether it turns things inside out, as a negative scale does
bool mirrors(const Mat4& m) {
    const float determinant = m[0] * (m[5] * m[10] - m[6] * m[9]) - m[4] * (m[1] * m[10] - m[2] * m[9]) +
                              m[8] * (m[1] * m[6] - m[2] * m[5]);
    return determinant < 0.0F;
}

} // namespace

ModelView::ModelView(const Device& device, const Around& around, const Model& model,
                     std::size_t framesInFlight, bool multisampled, bool aside)
    : device_(device), around_(around) {
    scene_.multisampled = multisampled;
    if (aside)
        aside_.emplace();
    Upload upload(device_);
    loadGeometry(upload, model);
    loadMaterials(upload, model);
    upload.finish();
    createDescriptors(model, framesInFlight);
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
    for (const Part& part : parts_) {
        const Look& look = looks_[part.material];
        (look.seeThrough || (look.sparse && !target.multisampled) ? target.seeThroughParts
                                                                  : target.solidParts)
            .push_back(part);
    }
    // Lower orders first, as Three.js draws them, and in each the cut-outs last: they are the dearer ones
    std::ranges::stable_sort(target.solidParts, {}, [&](const Part& part) {
        return std::pair(orders_[part.material], looks_[part.material].coverage);
    });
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
            const Ball ball = ballAround(from.vertices);
            part.centre = ball.centre;
            part.reach = ball.radius;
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
            const std::vector<bool>& casts = model.nodes[n].casts;
            part.casts = part.piece < casts.size() && casts[part.piece];
            parts_.push_back(part);
            if (part.casts && part.indexCount > 0)
                castingParts_.push_back(part);
        }
    }
    std::ranges::stable_partition(castingParts_, [&](const Part& part) {
        return part.material >= model.materials.size() ||
               model.materials[part.material].alphaMode != AlphaMode::Mask;
    });
}

void ModelView::loadMaterials(Upload& upload, const Model& model) {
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
    white_.emplace(device_, upload, Image{1, 1, {255, 255, 255, 255}}, Texture{},
                   TextureImage::Holds::Colour);
}

void ModelView::createDescriptors(const Model& model, std::size_t framesInFlight) {
    constexpr VkShaderStageFlags fragment = VK_SHADER_STAGE_FRAGMENT_BIT;
    constexpr VkDescriptorType uniform = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
    constexpr VkDescriptorType storage = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    constexpr VkDescriptorType texture = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    const std::size_t each = 1 + (aside_ ? std::size_t{kAside} : 0);
    const auto frames = static_cast<std::uint32_t>(framesInFlight * each);
    const auto looks = static_cast<std::uint32_t>(model.materials.size() + 1);
    const std::array sizes{
        VkDescriptorPoolSize{uniform, frames}, VkDescriptorPoolSize{storage, frames * 3},
        VkDescriptorPoolSize{texture, frames * 7 + looks * (static_cast<std::uint32_t>(kTextures) + 1)}};
    descriptors_.emplace(device_, frames + looks, sizes);

    const std::array frameBindings{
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
        VkDescriptorSetLayoutBinding{10, texture, 1, fragment, nullptr}};
    frameLayout_ = descriptors_->layout(frameBindings);
    std::array<VkDescriptorSetLayoutBinding, kTextures + 1> textureBindings{};
    for (std::uint32_t i = 0; i < textureBindings.size(); i++)
        textureBindings[i] = {i, texture, 1, fragment, nullptr};
    textureLayout_ = descriptors_->layout(textureBindings);

    staged_.resize(framesInFlight);
    reflects_.assign(framesInFlight, around_.environment.surroundings().imageView);
    mirrored_ = reflects_;
    for (std::size_t i = 0; i < framesInFlight; i++)
        bones_.push_back(std::make_unique<Buffer>(device_, std::span(boneMatrices_).size_bytes(),
                                                  VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                                                  Buffer::Memory::Shared));
    const auto addPicture = [&](Target& target, std::size_t frame) {
        target.constants.push_back(std::make_unique<Buffer>(
            device_, sizeof(FrameConstants), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, Buffer::Memory::Shared));
        const VkDescriptorSet set = target.sets.emplace_back(descriptors_->allocate(frameLayout_));
        descriptors_->write(set, 0, uniform,
                            VkDescriptorBufferInfo{target.constants.back()->handle(), 0, VK_WHOLE_SIZE});
        descriptors_->write(set, 1, storage, VkDescriptorBufferInfo{materials_->handle(), 0, VK_WHOLE_SIZE});
        descriptors_->write(set, 2, texture, around_.environment.surroundings());
        descriptors_->write(set, 3, texture, around_.environment.reflectionTable());
        descriptors_->write(set, 4, storage, VkDescriptorBufferInfo{skinned_->handle(), 0, VK_WHOLE_SIZE});
        descriptors_->write(set, 5, storage,
                            VkDescriptorBufferInfo{bones_[frame]->handle(), 0, VK_WHOLE_SIZE});
        descriptors_->write(set, 6, texture, around_.shadow.descriptor());
        for (std::uint32_t binding = 7; const VkDescriptorImageInfo& picture : around_.road.descriptors())
            descriptors_->write(set, binding++, texture, picture);
        descriptors_->write(set, 10, texture, around_.environment.surroundings());
    };
    for (std::size_t frame = 0; frame < framesInFlight; frame++) {
        addPicture(scene_, frame);
        for (std::size_t i = 0; aside_ && i < kAside; i++)
            addPicture(*aside_, frame);
    }
    for (std::size_t i = 0; i <= model.materials.size(); i++) {
        const Material m = i < model.materials.size() ? model.materials[i] : Material{};
        const VkDescriptorSet set = descriptors_->allocate(textureLayout_);
        const auto used = texturesOf(m);
        for (std::uint32_t t = 0; t < kTextures; t++) {
            const auto& from = kHolds[t] == TextureImage::Holds::Colour ? textures_ : dataTextures_;
            descriptors_->write(set, t, texture, (used[t] ? *from[*used[t]] : *white_).descriptor());
        }
        descriptors_->write(set, kDetailBinding, texture, around_.surfaces.descriptor(detailOf(m)));
        ownColours_.push_back(m.baseColorTexture ? textures_[*m.baseColorTexture].get() : &*white_);
        looks_.push_back({set, m.doubleSided, static_cast<float>(m.depthBias), m.depthWrite,
                          m.alphaMode == AlphaMode::Mask, m.coverage, m.coverage && m.sparse,
                          m.alphaMode == AlphaMode::Blend});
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

void ModelView::createPipelines(Target& target) const {
    const std::array layouts{frameLayout_, textureLayout_};
    PipelineOptions options;
    options.vertex = model_vert;
    options.fragment = model_frag;
    options.colourFormat = kSceneFormat;
    options.samples = sceneSamples(target.multisampled);
    options.vertexBytes = sizeof(Vertex);
    options.vertexAttributes = kVertexAttributes;
    options.depthTest = true;
    options.depthWrite = true;
    options.pushConstantBytes = sizeof(PartConstants);
    options.pushConstantStages = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
    options.descriptors = layouts;
    options.depthSetWhileDrawing = true;
    const auto make = [&](bool wet) {
        const std::array<VkBool32, 2> choices{finishes_ ? VK_TRUE : VK_FALSE, wet ? VK_TRUE : VK_FALSE};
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
    const std::array layouts{frameLayout_, textureLayout_};
    PipelineOptions options;
    options.vertexBytes = sizeof(Vertex);
    options.depthTest = true;
    options.pushConstantBytes = sizeof(PartConstants);
    options.pushConstantStages = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
    options.descriptors = layouts;

    options.vertex = shadow_vert;
    options.vertexAttributes = kShadowAttributes;
    options.depthWrite = true;
    shadow_.emplace(device_, options);
    options.fragment = shadow_frag;
    cutShadow_.emplace(device_, options);
}

void ModelView::prepare(std::size_t frame, const Shown& shown, const Scene& scene) {
    const std::span<const Mat4> nodes = shown.nodes;
    if (!nodes.empty() && nodes.size() != rest_.size())
        throw std::logic_error("These aren't the model's nodes");
    const std::span<const Mat4> from = nodes.empty() ? std::span<const Mat4>(rest_) : nodes;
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
    if (!skins_.empty()) {
        for (const Bones& skin : skins_)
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
        {static_cast<float>(scene.wet.lamps.size()), static_cast<float>(scene.wet.beams.size())},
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
    std::ranges::transform(scene.wet.beams, constants.wetBeams.begin(), [](const RoadBeam& beam) {
        return WetBeamConstants{four(beam.at, beam.strength), four(beam.aim, std::max(1.0, beam.range))};
    });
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
        const auto [at, shape, look, radius, halfWidth] = shapes_[i];
        const auto four = [](double x, double y, double z, double w) {
            return std::array{static_cast<float>(x), static_cast<float>(y), static_cast<float>(z),
                              static_cast<float>(w)};
        };
        constants.tyres[i] = constantsOf(shape);
        constants.tyreLooks[i] = four(look.worn, look.hot, look.grained, look.blistered);
        constants.tyreFits[i] = four(radius, halfWidth, look.pickedUp, 0.0);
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
        if (orders_[a.material] != orders_[b.material])
            return orders_[a.material] < orders_[b.material];
        return depth(a) > depth(b);
    });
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
    const VkBuffer vertices = vertices_->handle();
    constexpr VkDeviceSize start = 0;
    vkCmdBindVertexBuffers(commands, 0, 1, &vertices, &start);
    vkCmdBindIndexBuffer(commands, indices_->handle(), 0, VK_INDEX_TYPE_UINT32);
    const Pipeline* bound = nullptr;
    for (const Part& part : castingParts_) {
        const Mat4& world = nodes_[part.node];
        // What follows bones may be anywhere
        if (hidden_[part.node] || shareOf(part) == 0.0F ||
            (!part.skin && !reaches(map.draw, transform(world, part.centre), part.reach * stretch(world))))
            continue;
        const Look& look = looks_[part.material];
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
        if (look.cut)
            vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline.layout(), 1, 1,
                                    &look.textures, 0, nullptr);
        const PartConstants constants{world,
                                      part.material,
                                      part.skin ? skins_[*part.skin].first : kNoBones,
                                      part.toSkinned,
                                      0,
                                      {},
                                      static_cast<std::uint32_t>(cascade),
                                      1.0F,
                                      tyreOf(part)};
        vkCmdPushConstants(commands, pipeline.layout(),
                           VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof constants,
                           &constants);
        vkCmdDrawIndexed(commands, part.indexCount, 1, part.firstIndex, part.firstVertex, 0);
    }
}

void ModelView::draw(VkCommandBuffer commands, const Target& target, std::size_t picture,
                     const Pipeline& pipeline, const Pipeline* cutOut, const std::vector<Part>& parts) const {
    const VkBuffer vertices = vertices_->handle();
    constexpr VkDeviceSize start = 0;
    pipeline.bind(commands);
    vkCmdBindVertexBuffers(commands, 0, 1, &vertices, &start);
    vkCmdBindIndexBuffer(commands, indices_->handle(), 0, VK_INDEX_TYPE_UINT32);
    vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline.layout(), 0, 1,
                            &target.sets[picture], 0, nullptr);
    const Pipeline* bound = &pipeline;
    for (const Part& part : parts) {
        // A circuit's part left out (content/circuit_model)
        const float share = shareOf(part);
        if (part.indexCount == 0 || unseen_[part.node] || share == 0.0F)
            continue;
        // What follows bones may be anywhere
        if (const Mat4& world = nodes_[part.node];
            !part.skin &&
            !inPicture(target.toPicture, transform(world, part.centre), part.reach * stretch(world) + kWiden))
            continue;
        const std::uint32_t material = materialOf(part);
        const Look& look = looks_[material];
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
        vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline.layout(), 1, 1,
                                &look.textures, 0, nullptr);
        PartConstants constants{nodes_[part.node],
                                material,
                                part.skin ? skins_[*part.skin].first : kNoBones,
                                part.toSkinned,
                                0,
                                {},
                                0,
                                share,
                                tyreOf(part)};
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
