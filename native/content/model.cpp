#include "content/model.hpp"

#include "content/model_buffers.hpp"
#include "content/stored_number.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <fstream>
#include <map>
#include <numeric>
#include <ranges>
#include <stdexcept>
#include <utility>

namespace lcd {

namespace {

using glb::Buffers;
using glb::child;
using glb::fail;
using glb::Json;
using glb::list;
using glb::need;
using glb::number;
using glb::place;

/// Quantization needs no work of its own: accessors of every number type are read anyway
constexpr std::array<const char*, 7> kKnownExtensions{
    "EXT_meshopt_compression", "KHR_mesh_quantization", "KHR_materials_clearcoat", "KHR_materials_specular",
    "EXT_texture_webp",        "KHR_texture_basisu",    "KHR_texture_transform"};

constexpr const char* kCopied = "EXT_mesh_gpu_instancing";

/// Those that make Three.js's loader give a MeshPhysicalMaterial
constexpr std::array<const char*, 9> kPhysicalExtensions{
    "KHR_materials_clearcoat",    "KHR_materials_diffuse_roughness", "KHR_materials_dispersion",
    "KHR_materials_iridescence",  "KHR_materials_sheen",             "KHR_materials_transmission",
    "KHR_materials_volume",       "KHR_materials_ior",               "KHR_materials_specular"};

constexpr Matrix kIdentity{1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0};

struct Chunks {
    Json document;
    std::span<const std::byte> binary;
};

/// A GLB is a 12-byte header and then chunks, each with its length and kind in front: JSON first, then the
/// data
Chunks split(std::span<const std::byte> file) {
    constexpr std::uint32_t glTF = 0x46546C67;
    constexpr std::uint32_t json = 0x4E4F534A;
    constexpr std::uint32_t binary = 0x004E4942;
    const auto word = [&](std::size_t at) {
        std::uint32_t value = 0;
        for (std::size_t i = 0; i < 4; i++)
            value |= std::to_integer<std::uint32_t>(file[at + i]) << (8 * i);
        return value;
    };
    if (file.size() < 12 || word(0) != glTF)
        fail("it isn't a GLB file");
    if (word(4) != 2)
        fail("it is glTF " + std::to_string(word(4)) + ", not 2");
    Chunks chunks;
    for (std::size_t at = 12; file.size() - at >= 8;) {
        const std::size_t length = word(at);
        const std::uint32_t kind = word(at + 4);
        at += 8;
        if (length > file.size() - at)
            fail("it is cut short");
        const std::span<const std::byte> content = file.subspan(at, length);
        at += length;
        if (kind == json && chunks.document.is_null()) {
            const auto* text = reinterpret_cast<const char*>(content.data());
            chunks.document = Json::parse(text, text + content.size());
        } else if (kind == binary && chunks.binary.empty()) {
            chunks.binary = content;
        }
    }
    if (!chunks.document.is_object())
        fail("it has no description");
    return chunks;
}

template <std::size_t N>
std::array<double, N> numbers(const Json& object, const char* key, std::array<double, N> otherwise) {
    const Json& values = list(object, key);
    if (!object.contains(key))
        return otherwise;
    if (values.size() != N)
        fail(std::string(key) + " has the wrong length");
    std::array<double, N> out;
    std::ranges::transform(values, out.begin(), [](const Json& v) { return v.get<double>(); });
    return out;
}

Matrix localMatrix(const Json& node) {
    // Three.js's loader takes a matrix apart into the node's place, turn and scale, and its own comes of those
    if (node.contains("matrix"))
        return recomposed(multiply(numbers<16>(node, "matrix", kIdentity), kIdentity));
    const auto [tx, ty, tz] = numbers<3>(node, "translation", {0.0, 0.0, 0.0});
    const auto [x, y, z, w] = numbers<4>(node, "rotation", {0.0, 0.0, 0.0, 1.0});
    const auto [sx, sy, sz] = numbers<3>(node, "scale", {1.0, 1.0, 1.0});
    return placement({tx, ty, tz}, {x, y, z, w}, {sx, sy, sz});
}

class Reader {
public:
    /// @param copied whether it knows kCopied
    Reader(std::span<const std::byte> file, bool copied)
        : chunks_(split(file)), buffers_(chunks_.document, chunks_.binary), copied_(copied) {}

    Model read() {
        readExtensions();
        for (const Json& image : list(document(), "images"))
            model_.images.push_back(readImage(image));
        for (const Json& texture : list(document(), "textures"))
            model_.textures.push_back(readTexture(texture));
        for (const Json& material : list(document(), "materials"))
            model_.materials.push_back(readMaterial(material));
        for (const Json& mesh : list(document(), "meshes"))
            model_.meshes.push_back(readMesh(mesh));
        readNodes();
        readSkins();
        for (const Json& animation : list(document(), "animations"))
            model_.animations.push_back(readAnimation(animation));
        return std::move(model_);
    }

private:
    const Json& document() const { return chunks_.document; }

    void readExtensions() {
        const auto unknown = [this](const std::string& name) {
            return !(copied_ && name == kCopied) &&
                   std::ranges::find(kKnownExtensions, name) == kKnownExtensions.end();
        };
        for (const Json& name : list(document(), "extensionsRequired"))
            if (unknown(name.get<std::string>()))
                fail("it needs " + name.get<std::string>() + ", which is not supported yet");
        for (const Json& name : list(document(), "extensionsUsed"))
            if (unknown(name.get<std::string>()))
                model_.ignoredExtensions.push_back(name.get<std::string>());
    }

    Image readImage(const Json& image) {
        const auto view = place(image, "bufferView", list(document(), "bufferViews").size());
        if (!view)
            fail("a picture is in another file");
        return decodeImage(buffers_.view(*view));
    }

    Texture readTexture(const Json& texture) {
        constexpr std::size_t nearest = 9728;
        constexpr std::size_t linear = 9729;
        constexpr std::size_t linearMipmapLinear = 9987;
        const auto wrap = [](std::size_t mode) {
            switch (mode) {
            case 10497:
                return Wrap::Repeat;
            case 33648:
                return Wrap::Mirror;
            case 33071:
                return Wrap::Clamp;
            default:
                fail("unknown texture wrapping");
            }
        };
        Texture out;
        // A KTX2 picture first, then a WebP one, as Three.js takes them; the plain one is their stand-in
        const Json& extensions = child(texture, "extensions");
        const Json& ktx2 = child(extensions, "KHR_texture_basisu");
        const Json& webp = child(extensions, "EXT_texture_webp");
        const auto image = place(!ktx2.empty() ? ktx2 : !webp.empty() ? webp : texture, "source", model_.images.size());
        if (!image)
            fail("a texture without a picture");
        out.image = *image;
        const Json& samplers = list(document(), "samplers");
        if (const auto which = place(texture, "sampler", samplers.size())) {
            const Json& sampler = samplers[*which];
            const std::size_t smaller = number(sampler, "minFilter").value_or(linearMipmapLinear);
            out.wrapU = wrap(number(sampler, "wrapS").value_or(10497));
            out.wrapV = wrap(number(sampler, "wrapT").value_or(10497));
            out.smooth = number(sampler, "magFilter").value_or(linear) != nearest;
            out.mipmaps = smaller != nearest && smaller != linear;
        }
        return out;
    }

    /// @param key of the object in `owner` that names a texture
    std::optional<std::size_t> textureIn(const Json& owner, const char* key) const {
        const Json& use = child(owner, key);
        if (use.empty())
            return std::nullopt;
        if (number(use, "texCoord").value_or(0) != 0)
            fail("a second set of texture coordinates is not supported");
        need(use, "index");
        return place(use, "index", model_.textures.size());
    }

    /// Only for the pictures that converters repeat: the others are drawn as they lie
    static PicturePlace placeOf(const Json& owner, const char* key) {
        const Json& from = child(child(child(owner, key), "extensions"), "KHR_texture_transform");
        PicturePlace out;
        out.offset = numbers(from, "offset", out.offset);
        out.scale = numbers(from, "scale", out.scale);
        out.rotation = from.value("rotation", out.rotation);
        return out;
    }

    Material readMaterial(const Json& from) const {
        const Json& pbr = child(from, "pbrMetallicRoughness");
        const Json& extensions = child(from, "extensions");
        const Json& specular = child(extensions, "KHR_materials_specular");
        const Json& clearcoat = child(extensions, "KHR_materials_clearcoat");
        Material m;
        m.name = from.value("name", "");
        // What Three.js's loader makes of it, which the web's rules for circuits look at
        m.unlit = extensions.contains("KHR_materials_unlit");
        m.physical = std::ranges::any_of(kPhysicalExtensions, [&](const char* e) { return extensions.contains(e); });
        m.baseColor = numbers(pbr, "baseColorFactor", m.baseColor);
        m.metallic = pbr.value("metallicFactor", m.metallic);
        m.roughness = pbr.value("roughnessFactor", m.roughness);
        m.emissive = numbers(from, "emissiveFactor", m.emissive);
        m.normalScale = child(from, "normalTexture").value("scale", m.normalScale);
        m.occlusionStrength = child(from, "occlusionTexture").value("strength", m.occlusionStrength);
        m.specular = specular.value("specularFactor", m.specular);
        m.specularColor = numbers(specular, "specularColorFactor", m.specularColor);
        m.clearcoat = clearcoat.value("clearcoatFactor", m.clearcoat);
        m.clearcoatRoughness = clearcoat.value("clearcoatRoughnessFactor", m.clearcoatRoughness);
        const std::string alpha = from.value("alphaMode", "OPAQUE");
        if (alpha == "MASK")
            m.alphaMode = AlphaMode::Mask;
        else if (alpha == "BLEND")
            m.alphaMode = AlphaMode::Blend;
        else if (alpha != "OPAQUE")
            fail("unknown transparency \"" + alpha + "\"");
        m.depthWrite = m.alphaMode != AlphaMode::Blend;
        m.alphaCutoff = from.value("alphaCutoff", m.alphaCutoff);
        m.doubleSided = from.value("doubleSided", m.doubleSided);
        m.baseColorTexture = textureIn(pbr, "baseColorTexture");
        m.metallicRoughnessTexture = textureIn(pbr, "metallicRoughnessTexture");
        // Bumps that lie by a second set of coordinates are left out: only a few lamps and carbon weaves have
        // such
        if (number(child(from, "normalTexture"), "texCoord").value_or(0) == 0)
            m.normalTexture = textureIn(from, "normalTexture");
        m.occlusionTexture = textureIn(from, "occlusionTexture");
        m.emissiveTexture = textureIn(from, "emissiveTexture");
        m.specularTexture = textureIn(specular, "specularTexture");
        m.clearcoatTexture = textureIn(clearcoat, "clearcoatTexture");
        m.metallicRoughnessPlace = placeOf(pbr, "metallicRoughnessTexture");
        m.normalPlace = placeOf(from, "normalTexture");
        m.specularPlace = placeOf(specular, "specularTexture");
        m.clearcoatPlace = placeOf(clearcoat, "clearcoatTexture");
        if (from.contains("extras"))
            m.extras = from["extras"].dump();
        return m;
    }

    Mesh readMesh(const Json& from) {
        Mesh mesh;
        mesh.name = from.value("name", "");
        if (from.contains("extras"))
            mesh.extras = from["extras"].dump();
        for (const Json& part : list(from, "primitives"))
            mesh.parts.push_back(readPart(part));
        return mesh;
    }

    /// `createPrimitiveKey`: a value as JavaScript writes it into a string ("undefined" when it isn't there)
    static std::string geometryKey(const Json& from) {
        const auto text = [](const Json& object, const char* key) -> std::string {
            if (!object.is_object() || !object.contains(key))
                return "undefined";
            const Json& value = object[key];
            return value.is_string() ? value.get<std::string>() : value.dump();
        };
        const auto attributesKey = [&](const Json& attributes) {
            std::string out;
            if (attributes.is_object())
                for (const auto& [name, value] : attributes.items()) // nlohmann keeps keys sorted, as `.sort()`
                    out += name + ":" + (value.is_string() ? value.get<std::string>() : value.dump()) + ";";
            return out;
        };
        std::string key = text(from, "indices") + ":" + attributesKey(from.value("attributes", Json::object())) + ":" +
                          text(from, "mode");
        if (from.contains("targets") && from["targets"].is_array())
            for (const Json& target : from["targets"])
                key += ":" + attributesKey(target);
        return key;
    }

    MeshPart readPart(const Json& from) {
        constexpr std::size_t triangles = 4;
        if (number(from, "mode").value_or(triangles) != triangles)
            fail("a mesh isn't made of plain triangles");
        const std::size_t accessors = list(document(), "accessors").size();
        const Json& attributes = child(from, "attributes");
        const auto position = place(attributes, "POSITION", accessors);
        const auto normal = place(attributes, "NORMAL", accessors);
        if (!position)
            fail("a mesh without positions");
        const std::vector<float> positions = buffers_.floats(*position, 3);
        const std::size_t count = positions.size() / 3;
        const std::vector<float> normals =
            normal ? buffers_.floats(*normal, 3) : std::vector<float>(count * 3, 0.0F);
        std::vector<float> uvs(count * 2, 0.0F);
        const auto uv = place(attributes, "TEXCOORD_0", accessors);
        if (uv)
            uvs = buffers_.floats(*uv, 2);
        if (normals.size() != count * 3 || uvs.size() != count * 2)
            fail("a mesh whose lists don't match");

        MeshPart part;
        part.geometry = geometryKey(from);
        const Json& positionAccessor = list(document(), "accessors").at(*position);
        part.positionType = positionAccessor.value("componentType", 5126u);
        part.positionNormalized = positionAccessor.value("normalized", false);
        if (normal) {
            const Json& normalAccessor = list(document(), "accessors").at(*normal);
            part.normalType = normalAccessor.value("componentType", 5126u);
            part.normalNormalized = normalAccessor.value("normalized", false);
        }
        if (uv) {
            const Json& uvAccessor = list(document(), "accessors").at(*uv);
            part.uvType = uvAccessor.value("componentType", 5126u);
            part.uvNormalized = uvAccessor.value("normalized", false);
        } else {
            part.uvType = 0;
        }
        // Three.js names an attribute it doesn't know by its name in small letters
        if (attributes.is_object())
            for (const auto& [name, value] : attributes.items()) {
                std::string small = name;
                std::ranges::transform(small, small.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                part.drifting = part.drifting || small == "_drift";
            }
        part.vertices.resize(count);
        for (std::size_t i = 0; i < count; i++)
            part.vertices[i] = {{positions[3 * i], positions[3 * i + 1], positions[3 * i + 2]},
                                {normals[3 * i], normals[3 * i + 1], normals[3 * i + 2]},
                                {uvs[2 * i], uvs[2 * i + 1]}};
        readSkinned(attributes, count, part);
        readColours(attributes, count, part);
        if (const auto indices = place(from, "indices", accessors)) {
            part.indices = buffers_.indices(*indices);
        } else {
            part.indices.resize(count);
            std::iota(part.indices.begin(), part.indices.end(), 0U);
        }
        if (part.indices.size() % 3 != 0 ||
            std::ranges::any_of(part.indices, [&](std::uint32_t i) { return i >= count; }))
            fail("a mesh with impossible triangles");
        if (!normal)
            faceNormals(part);
        part.material = place(from, "material", model_.materials.size());
        readOcclusion(attributes, count, part);
        return part;
    }

    /// For a mesh that says nothing of how it faces: each corner as the triangles round it do, the larger ones more.
    /// Three.js shades such a mesh flat; those we have met are a circuit's colliders, which are never drawn
    static void faceNormals(MeshPart& part) {
        const auto at = [&](std::size_t i) {
            const std::array<float, 3>& p = part.vertices[part.indices[i]].position;
            return Vector3{p[0], p[1], p[2]};
        };
        std::vector<Vector3> sums(part.vertices.size());
        for (std::size_t i = 0; i < part.indices.size(); i += 3) {
            const Vector3 facing = cross(at(i + 1) - at(i), at(i + 2) - at(i));
            for (std::size_t c = 0; c < 3; c++)
                sums[part.indices[i + c]] = sums[part.indices[i + c]] + facing;
        }
        for (std::size_t v = 0; v < sums.size(); v++) {
            const double length = std::hypot(sums[v].x, sums[v].y, sums[v].z);
            if (length > 0.0)
                part.vertices[v].normal = {static_cast<float>(sums[v].x / length), static_cast<float>(sums[v].y / length),
                                           static_cast<float>(sums[v].z / length)};
        }
    }

    void readSkinned(const Json& attributes, std::size_t count, MeshPart& part) {
        const std::size_t accessors = list(document(), "accessors").size();
        const auto joints = place(attributes, "JOINTS_0", accessors);
        const auto weights = place(attributes, "WEIGHTS_0", accessors);
        if (!joints || !weights)
            return;
        const std::vector<float> which = buffers_.floats(*joints, 4);
        const std::vector<float> much = buffers_.floats(*weights, 4);
        if (which.size() != count * 4 || much.size() != count * 4)
            fail("a mesh whose lists don't match");
        part.skinned.resize(count);
        for (std::size_t i = 0; i < count; i++) {
            SkinnedVertex& v = part.skinned[i];
            // Three.js's SkinnedMesh.normalizeSkinWeights
            double sum = 0.0;
            for (std::size_t c = 0; c < 4; c++)
                sum += std::abs(double{much[4 * i + c]});
            const double scale = 1.0 / sum;
            for (std::size_t c = 0; c < 4; c++) {
                const float joint = which[4 * i + c];
                if (!(joint >= 0.0F && joint <= 65535.0F))
                    fail("a mesh with impossible bones");
                v.joints[c] = static_cast<std::uint32_t>(joint);
                v.weights[c] = std::isfinite(scale) ? static_cast<float>(much[4 * i + c] * scale) : c == 0 ? 1.0F : 0.0F;
            }
        }
    }

    void readColours(const Json& attributes, std::size_t count, MeshPart& part) {
        const auto colour = place(attributes, "COLOR_0", list(document(), "accessors").size());
        if (!colour)
            return;
        const std::size_t each =
            list(document(), "accessors").at(*colour).value("type", "") == "VEC3" ? 3 : 4;
        const std::vector<float> all = buffers_.floats(*colour, each);
        if (all.size() != count * each)
            fail("a mesh whose lists don't match");
        part.colours.resize(count);
        for (std::size_t i = 0; i < count; i++)
            for (std::size_t c = 0; c < 4; c++)
                part.colours[i][c] = c < each ? storedShare(all[each * i + c]) : 65535;
    }

    /// The web's vertex-occlusion.ts. A material that one mesh has it with is drawn so on all
    void readOcclusion(const Json& attributes, std::size_t count, MeshPart& part) {
        const auto open = place(attributes, "_OCCLUSION", list(document(), "accessors").size());
        if (!open || !part.material || !part.colours.empty())
            return;
        const std::vector<float> all = buffers_.floats(*open, 1);
        if (all.size() != count)
            fail("a mesh whose lists don't match");
        part.colours.resize(count);
        for (std::size_t i = 0; i < count; i++)
            part.colours[i] = {65535, 65535, 65535, storedShare(all[i])};
        model_.materials[*part.material].bakedOcclusion = true;
    }

    void readSkins() {
        for (const Json& from : list(document(), "skins")) {
            Skin skin;
            for (const Json& joint : list(from, "joints")) {
                if (!joint.is_number_unsigned() || joint.get<std::size_t>() >= model_.nodes.size())
                    fail("a skin with an impossible bone");
                skin.joints.push_back(joint.get<std::size_t>());
            }
            skin.toJoint.assign(skin.joints.size(), kIdentity);
            if (const auto fitted = place(from, "inverseBindMatrices", list(document(), "accessors").size())) {
                const std::vector<float> all = buffers_.floats(*fitted, 16);
                if (all.size() < skin.joints.size() * 16)
                    fail("a skin whose lists don't match");
                for (std::size_t i = 0; i < skin.joints.size() * 16; i++)
                    skin.toJoint[i / 16][i % 16] = double{all[i]};
            }
            model_.skins.push_back(std::move(skin));
        }
        const Json& nodes = list(document(), "nodes");
        for (std::size_t n = 0; n < nodes.size(); n++) {
            const auto skin = place(nodes[n], "skin", model_.skins.size());
            if (!skin || !model_.nodes[n].mesh)
                continue;
            // Nothing may reach past the skin's bones when it is drawn
            const std::size_t bones = model_.skins[*skin].joints.size();
            for (const MeshPart& part : model_.meshes[*model_.nodes[n].mesh].parts)
                for (const SkinnedVertex& v : part.skinned)
                    if (std::ranges::any_of(v.joints, [&](std::uint32_t j) { return j >= bones; }))
                        fail("a mesh with impossible bones");
            model_.nodes[n].skin = skin;
        }
    }

    Animation readAnimation(const Json& from) {
        Animation out;
        out.name = from.value("name", "");
        const Json& samplers = list(from, "samplers");
        const std::size_t accessors = list(document(), "accessors").size();
        for (const Json& moved : list(from, "channels")) {
            const Json& target = child(moved, "target");
            const auto node = place(target, "node", model_.nodes.size());
            const auto which = place(moved, "sampler", samplers.size());
            const std::string path = target.value("path", "");
            if (!node || !which || (path != "translation" && path != "rotation" && path != "scale"))
                continue;
            const Json& sampler = samplers[*which];
            const std::string between = sampler.value("interpolation", "LINEAR");
            const auto input = place(sampler, "input", accessors);
            const auto output = place(sampler, "output", accessors);
            if (!input || !output || (between != "LINEAR" && between != "STEP"))
                continue;
            AnimationChannel channel{*node,
                                     path == "rotation"      ? AnimationChannel::Path::Turn
                                     : path == "translation" ? AnimationChannel::Path::Position
                                                             : AnimationChannel::Path::Scale,
                                     between == "STEP",
                                     buffers_.floats(*input, 1),
                                     {}};
            channel.values = buffers_.floats(*output, channel.width());
            if (channel.times.empty() || channel.values.size() != channel.times.size() * channel.width())
                fail("an animation whose lists don't match");
            out.channels.push_back(std::move(channel));
        }
        return out;
    }

    std::optional<std::size_t> readCopies(const Json& from) {
        const Json& attributes = child(from, "attributes");
        if (attributes.empty())
            return std::nullopt;
        const std::size_t accessors = list(document(), "accessors").size();
        const auto translation = place(attributes, "TRANSLATION", accessors);
        const auto rotation = place(attributes, "ROTATION", accessors);
        const auto scale = place(attributes, "SCALE", accessors);
        const auto colour = place(attributes, "_COLOR_0", accessors);
        const std::array key{translation, rotation, scale, colour};
        if (const auto known = copiesRead_.find(key); known != copiesRead_.end())
            return known->second;
        const auto any = translation ? translation : rotation ? rotation : scale;
        if (!any)
            fail("copies without places");
        const std::size_t count = need(list(document(), "accessors").at(*any), "count");
        const auto numbersOf = [&](const std::optional<std::size_t>& accessor, std::size_t each) {
            std::vector<float> all;
            if (accessor && (all = buffers_.floats(*accessor, each)).size() != count * each)
                fail("copies whose lists don't match");
            return all;
        };
        const std::vector<float> at = numbersOf(translation, 3);
        const std::vector<float> turn = numbersOf(rotation, 4);
        const std::vector<float> size = numbersOf(scale, 3);
        const bool four =
            colour && list(document(), "accessors").at(*colour).value("type", std::string()) == "VEC4";
        const std::vector<float> tint = numbersOf(colour, four ? 4 : 3);
        Copies made;
        for (std::size_t i = 0; i < count; i++) {
            Vector3 position;
            Quaternion turned;
            Vector3 scaled{1.0, 1.0, 1.0};
            if (!at.empty())
                position = {at[3 * i], at[3 * i + 1], at[3 * i + 2]};
            if (!turn.empty())
                turned = {turn[4 * i], turn[4 * i + 1], turn[4 * i + 2], turn[4 * i + 3]};
            if (!size.empty())
                scaled = {size[3 * i], size[3 * i + 1], size[3 * i + 2]};
            made.places.push_back(placement(position, turned, scaled));
            if (const std::size_t each = four ? 4 : 3; !tint.empty())
                made.colours.push_back({tint[each * i], tint[each * i + 1], tint[each * i + 2]});
        }
        model_.copies.push_back(std::move(made));
        return copiesRead_[key] = model_.copies.size() - 1;
    }

    void readNodes() {
        const Json& nodes = list(document(), "nodes");
        for (const Json& from : nodes) {
            Node node;
            node.name = from.value("name", "");
            node.local = localMatrix(from);
            node.mesh = place(from, "mesh", model_.meshes.size());
            if (from.contains("extras"))
                node.extras = from["extras"].dump();
            if (copied_)
                node.copies = readCopies(child(child(from, "extensions"), kCopied));
            model_.nodes.push_back(std::move(node));
        }
        for (std::size_t i = 0; i < nodes.size(); i++)
            for (const Json& c : list(nodes[i], "children")) {
                if (!c.is_number_unsigned() || c.get<std::size_t>() >= nodes.size())
                    fail("a node with an impossible child");
                auto& parent = model_.nodes[c.get<std::size_t>()].parent;
                if (parent)
                    fail("a node with two parents");
                parent = i;
                model_.nodes[i].children.push_back(c.get<std::size_t>());
            }
        // With one parent each, a way up longer than there are nodes goes in a circle. Marking what is known
        // to end keeps this quick for long chains.
        std::vector<bool> ends(nodes.size(), false);
        for (std::size_t i = 0; i < nodes.size(); i++) {
            std::vector<std::size_t> way;
            for (std::optional<std::size_t> at = i; at && !ends[*at]; at = model_.nodes[*at].parent) {
                if (way.size() > nodes.size())
                    fail("nodes that contain themselves");
                way.push_back(*at);
            }
            for (const std::size_t n : way)
                ends[n] = true;
        }
        for (const Json& from : list(document(), "scenes")) {
            Scene scene;
            scene.name = from.value("name", "");
            if (from.contains("extras"))
                scene.extras = from["extras"].dump();
            for (const Json& r : list(from, "nodes")) {
                if (!r.is_number_unsigned() || r.get<std::size_t>() >= nodes.size())
                    fail("a scene with an impossible node");
                scene.nodes.push_back(r.get<std::size_t>());
            }
            model_.scenes.push_back(std::move(scene));
        }
        // The scene the file names, else its first, as Three.js's loader takes
        if (const auto shown = place(document(), "scene", model_.scenes.size()); shown || !model_.scenes.empty()) {
            model_.shownScene = shown.value_or(0);
            model_.roots = model_.scenes[*model_.shownScene].nodes;
        }
    }

    Chunks chunks_;
    Buffers buffers_;
    bool copied_;
    /// By their accessors
    std::map<std::array<std::optional<std::size_t>, 4>, std::size_t> copiesRead_;
    Model model_;
};

} // namespace

std::array<std::array<double, 3>, 2> PicturePlace::rows() const {
    const double c = std::cos(rotation);
    const double s = std::sin(rotation);
    return {{{scale[0] * c, scale[0] * s, offset[0]}, {-scale[1] * s, scale[1] * c, offset[1]}}};
}

std::vector<Matrix> Model::worldMatrices() const {
    std::vector<std::optional<Matrix>> known(nodes.size());
    std::vector<Matrix> world;
    world.reserve(nodes.size());
    for (std::size_t i = 0; i < nodes.size(); i++) {
        // Up to the first ancestor that is known, and back down
        std::vector<std::size_t> way;
        for (std::optional<std::size_t> at = i; at && !known[*at]; at = nodes[*at].parent)
            way.push_back(*at);
        for (const std::size_t n : std::views::reverse(way))
            known[n] = nodes[n].parent ? multiply(*known[*nodes[n].parent], nodes[n].local) : nodes[n].local;
        world.push_back(*known[i]);
    }
    return world;
}

namespace {

Model parsed(std::span<const std::byte> glb, bool copied) {
    try {
        return Reader(glb, copied).read();
    } catch (const Json::exception& e) {
        fail(e.what());
    }
}

std::vector<std::byte> bytesOf(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary | std::ios::ate);
    const std::streamoff size = in ? static_cast<std::streamoff>(in.tellg()) : -1;
    if (size < 0)
        throw std::runtime_error("Can't open " + file.string());
    std::vector<std::byte> bytes(static_cast<std::size_t>(size));
    in.seekg(0);
    if (!in.read(reinterpret_cast<char*>(bytes.data()), size))
        throw std::runtime_error("Can't read " + file.string());
    return bytes;
}

} // namespace

Model parseModel(std::span<const std::byte> glb) {
    return parsed(glb, false);
}

Model loadModel(const std::filesystem::path& file) {
    return parsed(bytesOf(file), false);
}

Model parseCopiedModel(std::span<const std::byte> glb) {
    return parsed(glb, true);
}

Model loadCopiedModel(const std::filesystem::path& file) {
    return parsed(bytesOf(file), true);
}

} // namespace lcd
