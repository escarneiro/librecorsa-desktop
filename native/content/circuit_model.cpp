#include "content/circuit_model.hpp"

#include "content/three_tree.hpp"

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
/// Strands a texel or two wide: in a material's name (`SPARSE_CUTOUT`), and in its object's
/// (scene-builder.ts: `THIN_NODE`)
constexpr const char* kSparse[] = {"fence", "chain", "chian", "wire", "grate", "cage", "catch", "mesh"};
constexpr const char* kThin[] = {"fence", "wire", "chain", "cage", "catch"};
// surface-detail.ts, in the order they are tried: what gets no detail whatever else its name says, and the
// kinds
constexpr const char* kNoSurface[] = {"glass",    "glaze",  "window", "water",  "lake",    "sea",    "river",
                                      "lamp",     "light",  "led",    "screen", "display", "sky",    "cloud",
                                      "collider", "shadow", "decal",  "logo",   "sign",    "banner", "advert",
                                      "building", "roof",   "facade", "house",  "tent",    "garage", "tower"};
constexpr const char* kKerbNames[] = {"kerb", "curb", "cord", "runoff", "run_off", "rumble", "sausage"};
constexpr const char* kGravelNames[] = {"gravel", "sand", "laterite", "hoggin", "pebble", "shingle"};
constexpr const char* kGrassNames[] = {"grass", "gras", "lawn", "verge", "turf", "field", "meadow"};
constexpr const char* kConcreteNames[] = {"concrete", "apron",   "paving",  "pavement",
                                          "cement",   "pitwall", "pit_wall"};
constexpr const char* kAsphaltNames[] = {"asph",     "apsh",    "tarmac",      "pitlane",
                                         "pit_lane", "parking", "service_road"};
// trackside-wet.ts: what rain makes of a material, by its name, in this order
constexpr const char* kNeverWet[] = {"glass", "glaze", "window",   "water", "lake",   "sea",
                                     "river", "lamp",  "light",    "led",   "screen", "display",
                                     "sky",   "cloud", "collider", "shadow"};
constexpr const char* kWetPaint[] = {"kerb",    "curb",   "cord",  "paint",   "runoff", "run_off",
                                     "marking", "stripe", "zebra", "helipad", "line"};
constexpr const char* kWetSoft[] = {"grass",  "gras",   "lawn",  "verge",    "terrain", "turf",
                                    "gravel", "sand",   "soil",  "dirt",     "mud",     "laterite",
                                    "clay",   "hoggin", "shore", "planting", "field",   "ground"};
constexpr const char* kWetMetal[] = {"metal", "steel", "chrome", "armco",  "rail",     "guard",
                                     "post",  "pole",  "truss",  "gantry", "scaffold", "fence"};
constexpr const char* kWetHard[] = {"concrete", "apron",  "wall",     "barrier", "tecpro", "block",
                                    "bridge",   "paving", "pavement", "stone",   "rock",   "revetment",
                                    "terrace",  "tyre",   "tire",     "brick",   "cement"};
constexpr const char* kWetAsphalt[] = {"asph",     "apsh",    "tarmac",  "road", "pitlane",
                                       "pit_lane", "parking", "service", "track"};
// wire-aa.ts: a cable by its name, whose triangles are thin and long: half of them have a shortest edge
// under, and half a longest edge over these (m)
constexpr const char* kCable[] = {"seil", "cable", "wire", "cbl"};
constexpr double kThinEdge = 0.05;
constexpr double kLongEdge = 0.5;
/// A tube's radius for each metre of the edges round it
constexpr double kRadiusOfEdge = 0.6;
constexpr double kThinnestCable = 0.002;
/// Normals nearer to each other than this (their tips, m) are the same
constexpr double kLeastTurn = 0.001;
/// About so many of its triangles are measured
constexpr std::size_t kMeasured = 4000;
/// Glassier than this, a surface gets no detail
constexpr double kLeastOpacity = 0.6;
constexpr double kSoftLow = 0.15;
constexpr double kSoftHigh = 0.85;
constexpr double kMostSoftShare = 0.45;
constexpr double kLeastKeptShare = 0.5;
constexpr int kSamplePx = 128;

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

/// Whether a tag is on, as the web's `inheritedTag` finds it: the nearest that isn't null or false counts, and may
/// still be off (0 or an empty text)
bool inherited(const Json& extras, const char* key, bool above) {
    const auto found = extras.find(key);
    return found == extras.end() || found->is_null() || *found == false ? above : truthy(*found);
}

/// Whether the name has one of the words, letters' case aside, as the web's regular expressions match
template <std::size_t N> bool says(const std::string& name, const char* const (&words)[N]) {
    std::string lower = name;
    std::ranges::transform(lower, lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return std::ranges::any_of(words, [&](const char* word) { return lower.find(word) != std::string::npos; });
}

/// Whether "net" is there with no other letter beside it
bool saysNet(const std::string& name) {
    const auto letter = [&](std::size_t i) {
        return i < name.size() && std::isalpha(static_cast<unsigned char>(name[i])) != 0;
    };
    for (std::size_t i = 0; i + 3 <= name.size(); i++) {
        constexpr const char* net[] = {"net"};
        if (says(name.substr(i, 3), net) && (i == 0 || !letter(i - 1)) && !letter(i + 3))
            return true;
    }
    return false;
}

SurfaceKind surfaceKindOf(const std::string& name) {
    if (says(name, kNoSurface))
        return SurfaceKind::None;
    if (says(name, kKerbNames))
        return SurfaceKind::Kerb;
    if (says(name, kGravelNames))
        return SurfaceKind::Gravel;
    if (says(name, kGrassNames))
        return SurfaceKind::Grass;
    if (says(name, kConcreteNames))
        return SurfaceKind::Concrete;
    return says(name, kAsphaltNames) ? SurfaceKind::Asphalt : SurfaceKind::None;
}

/// What the converter noted of a ground's closer picture, if it is whole
std::optional<GroundDetail> groundDetailOf(const Json& extras) {
    const auto found = extras.find("groundDetail");
    if (found == extras.end() || !found->is_object())
        return std::nullopt;
    const auto tile = found->find("tileM");
    const auto mean = found->find("mean");
    if (tile == found->end() || !tile->is_number() || tile->get<double>() <= 0.0 || mean == found->end() ||
        !mean->is_array() || mean->size() != 3 ||
        !std::ranges::all_of(*mean, [](const Json& v) { return v.is_number(); }))
        return std::nullopt;
    return GroundDetail{tile->get<double>(), mean->get<std::array<double, 3>>()};
}

/// Glass, haze and the like
bool isFaint(const Material& m) {
    return m.alphaMode == AlphaMode::Blend && m.baseColor[3] < kLeastOpacity;
}

/// @param converted whether it is from a converted circuit, where many names say nothing
WetKind wetKindOf(const std::string& name, bool converted) {
    if (says(name, kNeverWet))
        return WetKind::None;
    // "Kerb_RedWhite" is paint, "Barrier_Armco" metal, "Barrier_Tecpro" hard and "Track_Pitlane_Asphalt"
    // asphalt
    if (says(name, kWetPaint))
        return WetKind::Paint;
    if (says(name, kWetSoft))
        return WetKind::Soft;
    if (says(name, kWetMetal))
        return WetKind::Metal;
    if (says(name, kWetHard))
        return WetKind::Hard;
    if (says(name, kWetAsphalt))
        return WetKind::Asphalt;
    return converted ? WetKind::ByColour : WetKind::Other;
}

/// Whether some of it can be a hole, as Three.js's `alphaTest > 0`
bool isCutOut(const Material& m) {
    return m.alphaMode == AlphaMode::Mask && m.alphaCutoff > 0.0;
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
        // What Three.js's loader names the shown scene's top nodes
        const ThreeTree tree = threeTree(model_, "");
        std::vector<std::string> tops;
        for (const std::size_t top : tree.objects.front().children)
            tops.push_back(tree.objects[top].name);
        for (const ThreeObject& object : tree.objects)
            if (object.node && object.mesh)
                names_[{*object.node, object.part}] = object.name;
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
                    cut(model_.roots[r], false, false);
        for (std::size_t r = 0; r < model_.roots.size(); r++)
            visit(model_.roots[r], tops[r], false, false);
        // What the shown scene leaves out isn't there in Three.js
        std::vector<bool> shown(model_.nodes.size(), false);
        for (const ThreeObject& object : tree.objects)
            if (object.node)
                shown[*object.node] = true;
        for (std::size_t n = 0; n < shown.size(); n++)
            if (!shown[n])
                model_.nodes[n].hidden = true;
    }

private:
    /// The node's extras as Three.js keeps them on its object: a node of one part is that part's mesh, with the mesh's
    /// extras under its own
    Json nodeExtras(std::size_t n) const {
        const Node& node = model_.nodes[n];
        const bool onePart = node.mesh && model_.meshes[*node.mesh].parts.size() == 1;
        Json extras = onePart ? extrasObject(model_.meshes[*node.mesh].extras) : Json::object();
        extras.update(extrasObject(node.extras));
        return extras;
    }

    static bool hides(const Json& extras) { return flag(extras, "collider") || flag(extras, "hidden"); }

    /// The cut boxes, on the parts of Track_Model's nodes that are drawn
    void cut(std::size_t n, bool colliderAbove, bool cutAbove) {
        const Node& node = model_.nodes[n];
        const Json extras = nodeExtras(n);
        const bool collider = colliderAbove || hides(extras);
        const bool alreadyCut = inherited(extras, "sceneryCut", cutAbove);
        if (node.mesh) {
            Mesh& mesh = model_.meshes[*node.mesh];
            const Json own = mesh.parts.size() > 1 ? extrasObject(mesh.extras) : Json::object();
            if (!collider && !hides(own) && !inherited(own, "sceneryCut", alreadyCut))
                for (MeshPart& part : mesh.parts)
                    if (!cutAway(part))
                        cutBoxes(part, world_[n]);
        }
        for (const std::size_t child : node.children)
            cut(child, collider, alreadyCut);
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
                const Json own = extrasObject(model_.meshes[*node.mesh].extras);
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
        const std::size_t material = roughDiffuse(loaded);
        if (material != loaded)
            setMaterial(n, part, material);
        std::optional<int> offset;
        if (const auto found = kDecalNodes.find(top); found != kDecalNodes.end())
            offset = found->second;
        else if (decal)
            offset = -2;
        if (offset) {
            const auto key = std::make_tuple(material, *offset, decal);
            auto made = copies_.find(key);
            if (made == copies_.end()) {
                Material copy = copyOf(material);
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
            tellCutOut(made->second, n, part);
            tellGround(made->second, top, decal);
            if (!decal)
                tellCable(made->second, n, part);
            return;
        }
        tellCutOut(material, n, part);
        tellGround(material, top, decal);
        tellCable(material, n, part);
        // A converted circuit's paint, a millimetre or two over the ground under it
        if (model_.materials[material].unlit)
            return;
        const Json extras = extrasObject(model_.materials[material].extras);
        if (const auto depth = extras.find("depthOffset"); depth != extras.end() && depth->is_number())
            model_.materials[material].depthBias = -depth->get<double>();
    }

    /// A cut-out's edges, and whether it is sparse: the first part drawn in it decides (`registerCutout`)
    void tellCutOut(std::size_t material, std::size_t n, std::size_t part) {
        Material& m = model_.materials[material];
        if (!isCutOut(m) || m.coverage)
            return;
        const std::string& name = names_[{n, part}];
        m.coverage = true;
        m.sparse =
            !m.unlit && (says(m.name, kSparse) || saysNet(m.name) || says(name, kThin) || saysNet(name));
    }

    /// The road, and what the rest is made of: the first part drawn in it decides, but the road is always the
    /// road
    void tellGround(std::size_t material, const std::string& top, bool decal) {
        Material& m = model_.materials[material];
        if (m.unlit || m.road)
            return;
        if (!decal && m.alphaMode != AlphaMode::Blend &&
            (top == "Track_Asphalt_Road" ||
             (top == "Track_Model" &&
              std::ranges::find(mesh_.roadMaterials, m.name) != mesh_.roadMaterials.end()))) {
            shadeAnew(m);
            m.road = true;
            return;
        }
        if (!isFaint(m) && wetted_.insert(material).second)
            m.wet = wetKindOf(m.name, top == "Track_Model");
        if (!decal)
            giveSurface(material, surfaceKindOf(m.name));
    }

    /// A cable built as a tube: the first part drawn in the material that is thin and long makes it one
    void tellCable(std::size_t material, std::size_t n, std::size_t part) {
        Material& m = model_.materials[material];
        if (m.unlit || m.cable > 0.0 || isCutOut(m) || !says(m.name, kCable))
            return;
        const auto [thin, far] = edges(model_.meshes[*model_.nodes[n].mesh].parts[part], world_[n]);
        if (!(thin < kThinEdge) || !(far > kLongEdge))
            return;
        m.cable = std::max(kThinnestCable, thin * kRadiusOfEdge);
        m.alphaMode = AlphaMode::Blend;
        m.depthWrite = true;
    }

    /// Of the tube that has this edge round it, by how much its normals turn along it; 0 without normals that
    /// do. The web takes every tube for a hexagon, whose edges are as long as its radius: a bridge's thick
    /// cables, with many sides, would pass for wires and vanish far away.
    static double tubeRadius(const MeshPart& part, double edge, std::uint32_t a, std::uint32_t b) {
        const auto normal = [&](std::uint32_t vertex) {
            const auto& n = part.vertices[vertex].normal;
            return Vector3{n[0], n[1], n[2]};
        };
        const double turn = length(normal(a) - normal(b));
        return turn > kLeastTurn ? edge / turn : 0.0;
    }

    /// The middle one of its triangles' shortest edges and of their longest, in the world; endlessly thick
    /// without any
    static std::pair<double, double> edges(const MeshPart& part, const Matrix& world) {
        const std::size_t triangles = part.indices.size() / 3;
        if (triangles == 0)
            return {INFINITY, 0.0};
        std::vector<double> shortest;
        std::vector<double> longest;
        for (std::size_t t = 0; t < triangles; t += std::max<std::size_t>(1, triangles / kMeasured)) {
            std::array<Vector3, 3> corners;
            for (std::size_t k = 0; k < 3; k++) {
                const auto& at = part.vertices[part.indices[3 * t + k]].position;
                corners[k] = transformed({at[0], at[1], at[2]}, world);
            }
            const std::array lengths{length(corners[0] - corners[1]), length(corners[1] - corners[2]),
                                     length(corners[2] - corners[0])};
            const auto [least, most] = std::ranges::minmax(lengths);
            const auto across = static_cast<std::size_t>(std::ranges::min_element(lengths) - lengths.begin());
            shortest.push_back(std::max(least, tubeRadius(part, least, part.indices[3 * t + across],
                                                          part.indices[3 * t + (across + 1) % 3])));
            longest.push_back(most);
        }
        const auto middle = [](std::vector<double>& of) {
            const auto at = of.begin() + static_cast<std::ptrdiff_t>(of.size() / 2);
            std::ranges::nth_element(of, at);
            return *at;
        };
        return {middle(shortest), middle(longest)};
    }

    /// Once for each material, even if another shader took the detail away since
    void giveSurface(std::size_t material, SurfaceKind kind) {
        Material& m = model_.materials[material];
        if (kind != SurfaceKind::None && !isFaint(m) && surfaced_.insert(material).second)
            m.surface = kind;
    }

    /// The web's shaders for the road, for leaves and for a ground's closer picture take the place of any
    /// other
    static void shadeAnew(Material& m) {
        m.leaf = m.sparse = m.road = false;
        m.surface = SurfaceKind::None;
        m.wet = WetKind::None;
        dropGroundDetail(m);
    }

    /// The closer picture was never its light
    static void dropGroundDetail(Material& m) {
        if (m.groundDetail)
            m.emissiveTexture.reset();
        m.groundDetail.reset();
    }

    /// Three.js copies a material without what was changed in its shader, and the web tells its cut-outs
    /// apart by itself
    Material copyOf(std::size_t index) const {
        Material copy = model_.materials[index];
        shadeAnew(copy);
        copy.coverage = false;
        copy.cable = 0.0;
        return copy;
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
        Material copy = copyOf(index);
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
            const Json extras = extrasObject(m.extras);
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
        if (isCutOut(m) && m.baseColorTexture && m.doubleSided && !says(m.name, kSparse) &&
            !saysNet(m.name)) {
            const Json extras = extrasObject(m.extras);
            const auto depth = extras.find("depthOffset");
            if ((depth == extras.end() || !depth->is_number()) && !flag(extras, "decal")) {
                shadeAnew(m);
                m.leaf = true;
            }
        }
        if (m.emissiveTexture) {
            if (const auto detail = groundDetailOf(extrasObject(m.extras))) {
                shadeAnew(m);
                m.groundDetail = detail;
                Texture& closer = model_.textures[*m.emissiveTexture];
                closer.wrapU = closer.wrapV = Wrap::Repeat;
                giveSurface(index, SurfaceKind::Grass);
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
    /// Which materials were given their detail
    std::set<std::size_t> surfaced_;
    /// And that rain was given something to do with
    std::set<std::size_t> wetted_;
    /// What Three.js's loader names the object of a node's part
    std::map<std::pair<std::size_t, std::size_t>, std::string> names_;
    std::map<std::size_t, AlphaKind> kinds_;
    std::map<std::tuple<std::size_t, int, bool>, std::size_t> copies_;
    std::map<std::size_t, std::size_t> roughCopies_;
    std::optional<std::size_t> plain_;
};

} // namespace

AlphaKind alphaKind(const Image& image) {
    // Nor can the web version look into a KTX2 picture: its model says the kind, or it stays blended
    if (image.width < 1 || image.height < 1 || image.ktx2)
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

bool isBaked(const Model& model, const char* flag) {
    const ThreeTree tree = threeTree(model, "CircuitTrack");
    bool found = false;
    for (const ThreeObject& object : tree.objects) {
        if (object.name != "Track_Model")
            continue;
        const auto said = object.userData.find(flag);
        if (said == object.userData.end() || *said != true)
            return false;
        found = true;
    }
    return found;
}

void prepareCircuitModel(Model& model, const TrackMesh& mesh) {
    Preparer(model, mesh).run();
}

} // namespace lcd
