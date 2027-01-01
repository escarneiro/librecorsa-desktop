#include "content/shadow_casters.hpp"

#include "content/three_tree.hpp"

#include <algorithm>
#include <array>
#include <limits>
#include <optional>
#include <string>
#include <string_view>

namespace lcd {

namespace {

using Json = nlohmann::json;

/// `SHADOW_RECEIVE_ONLY`: ground and what is painted on it
constexpr std::array<std::string_view, 11> kGround{"Terrain",
                                                   "Lake",
                                                   "Track_Asphalt_Road",
                                                   "Track_Pitlane",
                                                   "Track_Runoff_Paint",
                                                   "Track_Markings",
                                                   "Track_Pit_Markings",
                                                   "Track_Runoff_Decals",
                                                   "Track_Kerbs",
                                                   "Track_Kerbs_Visual",
                                                   "Track_Kerb_Blocks"};
/// Lower than this, a part of a converted circuit throws no shadow (m)
constexpr double kTall = 1.2;

/// How tall it stands: the box round its own box's corners, turned into the world
double heightOf(const MeshPart& part, const Matrix& world) {
    if (part.vertices.empty())
        return -std::numeric_limits<double>::infinity();
    std::array<double, 3> low{};
    std::array<double, 3> high{};
    for (std::size_t axis = 0; axis < 3; axis++) {
        const auto [least, most] =
            std::ranges::minmax(part.vertices, {}, [&](const Vertex& v) { return v.position[axis]; });
        low[axis] = double{least.position[axis]};
        high[axis] = double{most.position[axis]};
    }
    double bottom = std::numeric_limits<double>::infinity();
    double top = -bottom;
    for (unsigned corner = 0; corner < 8; corner++) {
        const double y =
            transformed({(corner & 1U) != 0 ? high[0] : low[0], (corner & 2U) != 0 ? high[1] : low[1],
                         (corner & 4U) != 0 ? high[2] : low[2]},
                        world)
                .y;
        bottom = std::min(bottom, y);
        top = std::max(top, y);
    }
    return top - bottom;
}

/// The name in the file (`userData.name`, as Three.js's loader keeps it) of the object, or of the nearest
/// above it that has one; empty for none
std::string nameInFile(const Model& model, const ThreeTree& tree, std::size_t object) {
    for (std::optional<std::size_t> at = object; at && *at != 0; at = tree.objects[*at].parent) {
        const ThreeObject& o = tree.objects[*at];
        const bool isPart = o.mesh && model.meshes[*o.mesh].parts.size() > 1;
        // An extra of that name goes over a node's own name, and a node's own name over its mesh's extra
        Json name;
        const auto said = o.userData.find("name");
        const bool nodeSays = !isPart && o.node && extrasObject(model.nodes[*o.node].extras).contains("name");
        if (!isPart && o.node && !nodeSays && !model.nodes[*o.node].name.empty())
            name = model.nodes[*o.node].name;
        else if (said != o.userData.end())
            name = *said;
        if (!name.is_null() && name != false)
            return name.is_string() ? name.get<std::string>() : std::string();
    }
    return {};
}

} // namespace

void findCircuitCasters(Model& model, const TrackMesh& mesh) {
    const ThreeTree tree = threeTree(model, "CircuitTrack");
    const auto listed = [](const std::vector<std::string>& names, const std::string& name) {
        return std::ranges::find(names, name) != names.end();
    };
    tree.traverse([&](std::size_t at) {
        const ThreeObject& object = tree.objects[at];
        if (!object.mesh || !object.node)
            return;
        const MeshPart& part = model.meshes[*object.mesh].parts[object.part];
        std::string top;
        bool decal = false;
        std::optional<bool> shaped;
        std::optional<bool> said;
        for (std::size_t up = at; up != 0; up = *tree.objects[up].parent) {
            const ThreeObject& o = tree.objects[up];
            top = o.name;
            decal = decal || jsTruthy(o.userData, "decal");
            // The nearest that says something other than no
            if (const auto kept = o.userData.find("keepShape");
                !shaped && kept != o.userData.end() && !kept->is_null() && *kept != false)
                shaped = jsTruthy(o.userData, "keepShape");
            if (const auto extra = o.userData.find("castShadow");
                !said && extra != o.userData.end() && extra->is_boolean())
                said = extra->get<bool>();
        }
        const auto casts = [&] {
            if (!mesh.noShadowMeshes.empty() && (listed(mesh.noShadowMeshes, object.name) ||
                                                 listed(mesh.noShadowMeshes, nameInFile(model, tree, at))))
                return false;
            std::string material = part.material ? model.materials[*part.material].name : std::string();
            if (const auto name = object.userData.find("materialName");
                material.empty() && name != object.userData.end() && name->is_string())
                material = name->get<std::string>();
            if (!material.empty() && listed(mesh.noShadowMaterials, material))
                return false;
            if (said)
                return *said;
            if (top == "Track_Model") {
                const std::vector<bool>& found = model.nodes[*object.node].onGround;
                const auto own = object.userData.find("onGround");
                const bool onGround = (object.part < found.size() && found[object.part]) ||
                                      (own != object.userData.end() && *own == true);
                return !decal && !onGround && !shaped.value_or(false) && heightOf(part, object.world) > kTall;
            }
            const bool ground = decal || std::ranges::find(kGround, top) != kGround.end();
            return !ground &&
                   (top.starts_with("Prop_") || top.starts_with("Env_") || top.starts_with("Track_"));
        };
        std::vector<bool>& marks = model.nodes[*object.node].casts;
        marks.resize(model.meshes[*object.mesh].parts.size());
        marks[object.part] = casts();
    });
}

void findCarCasters(Model& model) {
    for (Node& node : model.nodes) {
        if (!node.mesh)
            continue;
        const std::vector<MeshPart>& parts = model.meshes[*node.mesh].parts;
        node.casts.resize(parts.size());
        for (std::size_t p = 0; p < parts.size(); p++)
            node.casts[p] =
                !parts[p].material || model.materials[*parts[p].material].alphaMode != AlphaMode::Blend;
    }
}

std::array<double, 2> contactFootprint(std::string_view vehicle) {
    // Those that drive here so far: another one needs its line
    if (vehicle == "nissan-r33-jgtc" || vehicle == "nissan-r32-jtcc")
        return {2.5, 5.3};
    if (vehicle == "amg-gt3" || vehicle == "lc-gt3")
        return {2.7, 5.6};
    if (vehicle == "lc-lmdh")
        return {2.6, 5.9};
    if (vehicle == "lc25" || vehicle == "lc26")
        return {2.6, 6.4};
    return {2.5, 5.1};
}

} // namespace lcd
