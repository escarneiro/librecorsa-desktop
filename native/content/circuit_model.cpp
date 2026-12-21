#include "content/circuit_model.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <map>
#include <set>
#include <tuple>

namespace lcd {

namespace {

using Json = nlohmann::json;

/// The circuits' paint, drawn over the asphalt and run-off: pulled towards the eye by this much (`DECAL_NODES`)
const std::map<std::string, int> kDecalNodes{
    {"Track_Markings", -2},    {"Track_Pit_Markings", -2}, {"Track_Runoff_Decals", -2}, {"Track_Kerbs", -1},
    {"Track_Kerbs_Visual", -1}, {"Track_Kerb_Blocks", -2},  {"Track_Runoff_Paint", -1},
};

// scan-materials.ts
constexpr const char* kMetal[] = {"metal", "steel", "chrome", "armco", "rail", "guard", "post", "pole", "truss"};
constexpr const char* kGround[] = {"asph",    "apsh",   "road", "tarmac", "grass",    "gras",  "terrain", "ground",
                                   "curb",    "kerb",   "cord", "gravel", "sand",     "concrete", "runoff"};
constexpr const char* kConcrete[] = {"concrete"};
constexpr double kSoftLow = 0.15;
constexpr double kSoftHigh = 0.85;
constexpr double kMostSoftShare = 0.45;
constexpr double kLeastKeptShare = 0.5;
constexpr int kSamplePx = 128;

/// An object's extras as Three.js keeps them: only an object's, merged
Json extrasOf(const std::string& text) {
    if (text.empty())
        return Json::object();
    Json out = Json::parse(text, nullptr, false);
    return out.is_object() ? out : Json::object();
}

/// As JavaScript's `if (value)`
bool truthy(const Json& value) {
    if (value.is_boolean())
        return value.get<bool>();
    if (value.is_number())
        return value.get<double>() != 0.0 && !std::isnan(value.get<double>());
    if (value.is_string())
        return !value.get<std::string>().empty();
    return value.is_object() || value.is_array();
}

bool flag(const Json& extras, const char* key) {
    const auto found = extras.find(key);
    return found != extras.end() && truthy(*found);
}

/// Three.js's `PropertyBinding.sanitizeNodeName`: JavaScript's white space to "_", and no "[", "]", ".", ":" or "/"
std::string sanitized(const std::string& name) {
    // JavaScript's \s beyond ASCII, in UTF-8
    static const std::vector<std::string> kWideSpaces{
        "\u00a0", "\u1680", "\u2000", "\u2001", "\u2002", "\u2003", "\u2004", "\u2005", "\u2006", "\u2007",
        "\u2008", "\u2009", "\u200a", "\u2028", "\u2029", "\u202f", "\u205f", "\u3000", "\ufeff"};
    std::string out;
    for (std::size_t i = 0; i < name.size();) {
        const char c = name[i];
        if (c == ' ' || (c >= '\t' && c <= '\r')) {
            out += '_';
            i++;
            continue;
        }
        if (c == '[' || c == ']' || c == '.' || c == ':' || c == '/') {
            i++;
            continue;
        }
        const auto wide = std::ranges::find_if(kWideSpaces, [&](const std::string& w) { return name.compare(i, w.size(), w) == 0; });
        if (wide != kWideSpaces.end()) {
            out += '_';
            i += wide->size();
            continue;
        }
        out += c;
        i++;
    }
    return out;
}

/// Whether the name has one of the words, letters' case aside, as the web's regular expressions match
template <std::size_t N> bool says(const std::string& name, const char* const (&words)[N]) {
    std::string lower = name;
    std::ranges::transform(lower, lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return std::ranges::any_of(words, [&](const char* word) { return lower.find(word) != std::string::npos; });
}

class Preparer {
public:
    Preparer(Model& model, const TrackMesh& mesh) : model_(model), mesh_(mesh), world_(model.worldMatrices()) {
        users_.assign(model.meshes.size(), 0);
        for (const Node& node : model.nodes)
            if (node.mesh)
                users_[*node.mesh]++;
    }

    void run() {
        const std::vector<std::string> tops = topNames();
        // Three.js's loader gives the parts without a material all the same one: cleaned for one, it is for all
        for (Mesh& mesh : model_.meshes)
            for (MeshPart& part : mesh.parts)
                if (!part.material)
                    part.material = plainMaterial();
        // Nodes drawing one mesh share its triangles in Three.js: each one's cut takes them from all, so the cuts come
        // first, before any node is given a copy of its own
        if (!mesh_.cutBoxes.empty())
            for (std::size_t r = 0; r < model_.roots.size(); r++)
                if (tops[r] == "Track_Model")
                    cut(model_.roots[r], false);
        for (std::size_t r = 0; r < model_.roots.size(); r++)
            visit(model_.roots[r], tops[r], false, false);
    }

private:
    /// What Three.js's loader names the shown scene's top nodes (`createUniqueName`): a name already taken gets a
    /// number, so only the first of a name is that name. The scenes' names are taken first, each scene's own and then its
    /// nodes, depth first; the meshes' names after all of them. A top node without a name that is one mesh part takes
    /// its mesh's name.
    std::vector<std::string> topNames() const {
        std::set<std::string> taken;
        std::vector<std::optional<std::string>> named(model_.nodes.size());
        std::vector<bool> seen(model_.nodes.size(), false);
        const auto claim = [&](const std::string& raw) {
            const std::string name = sanitized(raw);
            return taken.insert(name).second ? name : name + "_1";
        };
        std::vector<std::size_t> order;
        for (const Scene& scene : model_.scenes) {
            if (!scene.name.empty())
                claim(scene.name);
            std::vector<std::size_t> stack(scene.nodes.rbegin(), scene.nodes.rend());
            while (!stack.empty()) {
                const std::size_t n = stack.back();
                stack.pop_back();
                if (seen[n])
                    continue;
                seen[n] = true;
                order.push_back(n);
                if (!model_.nodes[n].name.empty())
                    named[n] = claim(model_.nodes[n].name);
                const auto& children = model_.nodes[n].children;
                stack.insert(stack.end(), children.rbegin(), children.rend());
            }
        }
        // The meshes are named as they finish loading: taken here in the nodes' order
        std::map<std::size_t, std::string> meshNames;
        for (const std::size_t n : order)
            if (const auto& m = model_.nodes[n].mesh; m && !meshNames.contains(*m)) {
                const std::string& name = model_.meshes[*m].name;
                meshNames[*m] = claim(name.empty() ? "mesh_" + std::to_string(*m) : name);
            }
        std::vector<std::string> out;
        for (const std::size_t r : model_.roots) {
            const Node& node = model_.nodes[r];
            if (named[r])
                out.push_back(*named[r]);
            else if (node.mesh && model_.meshes[*node.mesh].parts.size() == 1)
                out.push_back(meshNames[*node.mesh]);
            else
                out.emplace_back();
        }
        return out;
    }

    /// The node's extras as Three.js keeps them on its object: a node of one part is that part's mesh, with the mesh's
    /// extras under its own
    Json nodeExtras(std::size_t n) const {
        const Node& node = model_.nodes[n];
        const bool onePart = node.mesh && model_.meshes[*node.mesh].parts.size() == 1;
        Json extras = onePart ? extrasOf(model_.meshes[*node.mesh].extras) : Json::object();
        extras.update(extrasOf(node.extras));
        return extras;
    }

    static bool hides(const Json& extras) { return flag(extras, "collider") || flag(extras, "hidden"); }

    /// The cut boxes, on the parts of Track_Model's nodes that are drawn
    void cut(std::size_t n, bool colliderAbove) {
        const Node& node = model_.nodes[n];
        const bool collider = colliderAbove || hides(nodeExtras(n));
        if (node.mesh) {
            Mesh& mesh = model_.meshes[*node.mesh];
            const bool partCollider = mesh.parts.size() > 1 && hides(extrasOf(mesh.extras));
            if (!collider && !partCollider)
                for (MeshPart& part : mesh.parts)
                    if (!cutAway(part))
                        cutBoxes(part, world_[n]);
        }
        for (const std::size_t child : node.children)
            cut(child, collider);
    }

    void visit(std::size_t n, const std::string& top, bool colliderAbove, bool decalAbove) {
        const Node& node = model_.nodes[n];
        const std::size_t parts = node.mesh ? model_.meshes[*node.mesh].parts.size() : 0;
        const Json extras = nodeExtras(n);
        const bool collider = colliderAbove || hides(extras);
        const bool decal = decalAbove || flag(extras, "decal");
        if (parts == 1) {
            handle(n, 0, top, collider, decal);
        } else {
            if (collider)
                model_.nodes[n].hidden = true;
            if (parts > 1) {
                const Json own = extrasOf(model_.meshes[*node.mesh].extras);
                const bool partCollider = collider || hides(own);
                const bool partDecal = decal || flag(own, "decal");
                for (std::size_t p = 0; p < parts; p++)
                    handlePart(n, p, top, partCollider, partDecal);
            }
        }
        const std::vector<std::size_t> children = model_.nodes[n].children;
        for (const std::size_t child : children)
            visit(child, top, collider, decal);
    }

    /// A node that is one mesh part
    void handle(std::size_t n, std::size_t part, const std::string& top, bool collider, bool decal) {
        if (collider) {
            model_.nodes[n].hidden = true;
            return;
        }
        if (!shape(n, part, top)) {
            model_.nodes[n].hidden = true;
            return;
        }
        paint(n, part, top, decal);
    }

    /// A part of a node's mesh of several
    void handlePart(std::size_t n, std::size_t part, const std::string& top, bool collider, bool decal) {
        if (collider || !shape(n, part, top)) {
            // Left with no triangles, so the parts keep their places
            ownMesh(n).parts[part].indices.clear();
            return;
        }
        paint(n, part, top, decal);
    }

    /// Cut materials and the old kerbs (the boxes were cut first); false when the part is left out
    bool shape(std::size_t n, std::size_t part, const std::string& top) const {
        if (top == "Track_Model" && cutAway(model_.meshes[*model_.nodes[n].mesh].parts[part]))
            return false;
        return top != "Track_Kerbs_Visual";
    }

    /// Of a cut material (`isCutMaterialMesh`)
    bool cutAway(const MeshPart& part) const {
        return !mesh_.cutMaterials.empty() &&
               std::ranges::find(mesh_.cutMaterials, materialName(part.material)) != mesh_.cutMaterials.end();
    }

    void paint(std::size_t n, std::size_t part, const std::string& top, bool decal) {
        const std::size_t loaded = *model_.meshes[*model_.nodes[n].mesh].parts[part].material;
        if (top == "Track_Model")
            clean(loaded);
        const std::optional<std::size_t> material = roughDiffuse(loaded);
        if (material != loaded)
            setMaterial(n, part, *material);
        std::optional<int> offset;
        if (const auto found = kDecalNodes.find(top); found != kDecalNodes.end())
            offset = found->second;
        else if (decal)
            offset = -2;
        if (offset) {
            const auto key = std::make_tuple(*material, *offset, decal);
            auto made = copies_.find(key);
            if (made == copies_.end()) {
                Material copy = model_.materials[*material];
                // Three.js's MeshBasicMaterial is copied and put after, but left on the ground
                if (!copy.unlit) {
                    copy.depthBias = -static_cast<double>(*offset);
                    if (decal)
                        copy.depthWrite = false;
                }
                copy.drawOrder = 1;
                model_.materials.push_back(std::move(copy));
                made = copies_.emplace(key, model_.materials.size() - 1).first;
            }
            setMaterial(n, part, made->second);
            return;
        }
        // A converted circuit's paint, a millimetre or two over the ground under it
        if (model_.materials[*material].unlit)
            return;
        const Json extras = extrasOf(model_.materials[*material].extras);
        if (const auto depth = extras.find("depthOffset"); depth != extras.end() && depth->is_number())
            model_.materials[*material].depthBias = -depth->get<double>();
    }

    /// The web gives concrete a rough diffuse lobe (`withRoughDiffuse`): on a physical material in place, else on a
    /// copy made where the material is first met, and shared from there. Here only the copy, which the port draws
    /// alike, matters: one made before a node of Track_Model cleaned the material keeps it as it was.
    std::size_t roughDiffuse(std::size_t index) {
        const Material& m = model_.materials[index];
        if (m.unlit || m.physical || !says(m.name, kConcrete))
            return index;
        const auto made = roughCopies_.find(index);
        if (made != roughCopies_.end())
            return made->second;
        Material copy = m;
        model_.materials.push_back(std::move(copy));
        return roughCopies_[index] = model_.materials.size() - 1;
    }

    std::string materialName(const std::optional<std::size_t>& material) const {
        return material ? model_.materials[*material].name : std::string();
    }

    /// glTF's plain white material, once (Three.js's loader makes one for all the parts without)
    std::size_t plainMaterial() {
        if (!plain_) {
            model_.materials.push_back(Material{});
            plain_ = model_.materials.size() - 1;
        }
        return *plain_;
    }

    /// The part's material, for this node only
    std::size_t setMaterial(std::size_t n, std::size_t part, std::size_t material) {
        const Mesh& shared = model_.meshes[*model_.nodes[n].mesh];
        if (shared.parts[part].material != material)
            ownMesh(n).parts[part].material = material;
        return material;
    }

    /// The node's mesh, copied if another node uses it too
    Mesh& ownMesh(std::size_t n) {
        std::size_t& index = *model_.nodes[n].mesh;
        if (users_[index] > 1) {
            users_[index]--;
            Mesh copy = model_.meshes[index];
            model_.meshes.push_back(std::move(copy));
            users_.push_back(1);
            index = model_.meshes.size() - 1;
        }
        return model_.meshes[index];
    }

    /// The scan's values that no real surface has, and a see-through material that is really opaque or cut out
    void clean(std::size_t index) {
        if (!cleaned_.insert(index).second)
            return;
        Material& m = model_.materials[index];
        // Three.js's MeshBasicMaterial is left as it is
        if (m.unlit)
            return;
        // Three.js reads metalness and roughness from the one texture
        if (!m.metallicRoughnessTexture) {
            m.metallic = says(m.name, kMetal) ? std::min(m.metallic, 0.6) : 0.0;
            m.roughness = std::max(m.roughness, says(m.name, kGround) ? 0.8 : 0.65);
        }
        if (m.alphaMode == AlphaMode::Blend && m.baseColorTexture && m.baseColor[3] >= 0.99) {
            const Json extras = extrasOf(m.extras);
            std::optional<AlphaKind> kind;
            if (const auto stored = extras.find("alphaKind"); stored != extras.end() && stored->is_string()) {
                const std::string said = stored->get<std::string>();
                if (said == "opaque")
                    kind = AlphaKind::Opaque;
                else if (said == "cutout")
                    kind = AlphaKind::Cutout;
                else if (said == "soft")
                    kind = AlphaKind::Soft;
            }
            if (!kind)
                kind = kindOf(model_.textures[*m.baseColorTexture].image);
            if (*kind == AlphaKind::Opaque) {
                m.alphaMode = AlphaMode::Opaque;
                m.depthWrite = true;
            } else if (*kind == AlphaKind::Cutout) {
                // A blended material had no cut of its own
                m.alphaMode = AlphaMode::Mask;
                m.alphaCutoff = 0.5;
                m.depthWrite = true;
            }
        }
    }

    AlphaKind kindOf(std::size_t image) {
        const auto known = kinds_.find(image);
        if (known != kinds_.end())
            return known->second;
        return kinds_[image] = alphaKind(model_.images[image]);
    }

    /// Leaves out the triangles whose middle is in a box (scenery-cuts.ts)
    void cutBoxes(MeshPart& part, const Matrix& world) const {
        if (part.vertices.empty())
            return;
        Vector3 low{part.vertices.front().position[0], part.vertices.front().position[1],
                    part.vertices.front().position[2]};
        Vector3 high = low;
        for (const Vertex& v : part.vertices) {
            low = {std::min(low.x, double{v.position[0]}), std::min(low.y, double{v.position[1]}),
                   std::min(low.z, double{v.position[2]})};
            high = {std::max(high.x, double{v.position[0]}), std::max(high.y, double{v.position[1]}),
                    std::max(high.z, double{v.position[2]})};
        }
        // The box in the world, round its eight corners turned
        Vector3 worldLow{INFINITY, INFINITY, INFINITY};
        Vector3 worldHigh{-INFINITY, -INFINITY, -INFINITY};
        for (int corner = 0; corner < 8; corner++) {
            const Vector3 p = transformed(
                {(corner & 1) != 0 ? high.x : low.x, (corner & 2) != 0 ? high.y : low.y, (corner & 4) != 0 ? high.z : low.z},
                world);
            worldLow = {std::min(worldLow.x, p.x), std::min(worldLow.y, p.y), std::min(worldLow.z, p.z)};
            worldHigh = {std::max(worldHigh.x, p.x), std::max(worldHigh.y, p.y), std::max(worldHigh.z, p.z)};
        }
        std::vector<SceneryCutBox> hit;
        for (const SceneryCutBox& b : mesh_.cutBoxes)
            if (worldLow.x <= b[3] && worldHigh.x >= b[0] && worldLow.y <= b[4] && worldHigh.y >= b[1] &&
                worldLow.z <= b[5] && worldHigh.z >= b[2])
                hit.push_back(b);
        if (hit.empty())
            return;
        std::vector<std::uint32_t> kept;
        for (std::size_t t = 0; t + 2 < part.indices.size(); t += 3) {
            Vector3 c{0.0, 0.0, 0.0};
            for (std::size_t k = 0; k < 3; k++) {
                const auto& at = part.vertices[part.indices[t + k]].position;
                c = {c.x + at[0], c.y + at[1], c.z + at[2]};
            }
            c = transformed({c.x * (1.0 / 3.0), c.y * (1.0 / 3.0), c.z * (1.0 / 3.0)}, world);
            const bool inside = std::ranges::any_of(hit, [&](const SceneryCutBox& b) {
                return c.x >= b[0] && c.x <= b[3] && c.y >= b[1] && c.y <= b[4] && c.z >= b[2] && c.z <= b[5];
            });
            if (!inside)
                kept.insert(kept.end(), part.indices.begin() + static_cast<std::ptrdiff_t>(t),
                            part.indices.begin() + static_cast<std::ptrdiff_t>(t + 3));
        }
        part.indices = std::move(kept);
    }

    Model& model_;
    const TrackMesh& mesh_;
    const std::vector<Matrix> world_;
    /// How many nodes draw each mesh
    std::vector<std::size_t> users_;
    std::set<std::size_t> cleaned_;
    std::map<std::size_t, AlphaKind> kinds_;
    std::map<std::tuple<std::size_t, int, bool>, std::size_t> copies_;
    std::map<std::size_t, std::size_t> roughCopies_;
    std::optional<std::size_t> plain_;
};

} // namespace

AlphaKind alphaKind(const Image& image) {
    if (image.width < 1 || image.height < 1)
        return AlphaKind::Soft;
    int transparent = 0;
    int soft = 0;
    int visible = 0;
    int kept = 0;
    // Chromium draws it on the canvas with plain bilinear sampling at each pixel's middle (no smaller copies, edges held):
    // 421 pictures of every kind and size read so, as alpha-kind-reference.ts shows
    const auto alphaAt = [&](int x, int y) {
        return static_cast<double>(
            image.pixels[(static_cast<std::size_t>(y) * static_cast<std::size_t>(image.width) + static_cast<std::size_t>(x)) * 4 + 3]);
    };
    const auto spot = [](int i, int size) {
        const double at = std::clamp((i + 0.5) * size / kSamplePx - 0.5, 0.0, static_cast<double>(size - 1));
        const int low = static_cast<int>(std::floor(at));
        return std::tuple{low, std::min(low + 1, size - 1), at - low};
    };
    for (int y = 0; y < kSamplePx; y++)
        for (int x = 0; x < kSamplePx; x++) {
            const auto [x0, x1, fx] = spot(x, image.width);
            const auto [y0, y1, fy] = spot(y, image.height);
            const double top = alphaAt(x0, y0) * (1.0 - fx) + alphaAt(x1, y0) * fx;
            const double bottom = alphaAt(x0, y1) * (1.0 - fx) + alphaAt(x1, y1) * fx;
            const double a = std::round(top * (1.0 - fy) + bottom * fy) / 255.0;
            if (a < 0.95)
                transparent++;
            if (a > kSoftLow && a < kSoftHigh)
                soft++;
            if (a > 0.02)
                visible++;
            if (a >= 0.5)
                kept++;
        }
    if (transparent == 0)
        return AlphaKind::Opaque;
    if (static_cast<double>(soft) / transparent <= kMostSoftShare &&
        static_cast<double>(kept) / std::max(visible, 1) >= kLeastKeptShare)
        return AlphaKind::Cutout;
    return AlphaKind::Soft;
}

void prepareCircuitModel(Model& model, const TrackMesh& mesh) {
    Preparer(model, mesh).run();
}

} // namespace lcd
