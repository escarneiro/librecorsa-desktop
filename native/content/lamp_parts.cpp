#include "content/lamp_parts.hpp"

#include "content/extfx_values.hpp"

#include <algorithm>
#include <cmath>
#include <ranges>
#include <utility>

namespace lcd {

void LampBox::add(const Vector3& p) {
    low = {std::min(low.x, p.x), std::min(low.y, p.y), std::min(low.z, p.z)};
    high = {std::max(high.x, p.x), std::max(high.y, p.y), std::max(high.z, p.z)};
}

LampBox boxOf(const Model& model, const ThreeObject& mesh) {
    LampBox own;
    for (const Vertex& v : model.meshes[*mesh.mesh].parts[mesh.part].vertices)
        own.add({v.position[0], v.position[1], v.position[2]});
    LampBox out;
    if (own.empty())
        return out;
    for (std::size_t corner = 0; corner < 8; corner++)
        out.add(transformed({(corner & 4) != 0 ? own.high.x : own.low.x,
                             (corner & 2) != 0 ? own.high.y : own.low.y,
                             (corner & 1) != 0 ? own.high.z : own.low.z},
                            mesh.world));
    return out;
}

bool inCabin(const Vector3& at, const std::array<double, 3>& eye) {
    return std::abs(at.x) <= 0.8 && at.y >= eye[1] - 0.9 && at.y <= eye[1] + 0.45 && at.z >= eye[2] - 0.7 &&
           at.z <= eye[2] + 1.2;
}

bool inCabin(const Model& model, const ThreeTree& tree, std::size_t object,
             const std::array<double, 3>& eye) {
    // With all that hangs from it
    LampBox box;
    tree.traverse(object, [&](std::size_t o) {
        if (!tree.objects[o].mesh)
            return;
        const LampBox one = boxOf(model, tree.objects[o]);
        if (!one.empty()) {
            box.add(one.low);
            box.add(one.high);
        }
    });
    return inCabin(box.empty() ? Vector3{} : box.middle(), eye);
}

Material materialOf(const Model& model, const ThreeObject& mesh) {
    const auto& m = model.meshes[*mesh.mesh].parts[mesh.part].material;
    return m ? model.materials[*m] : Material{};
}

std::vector<LampSlot> lampSlots(const Model& model, const ThreeTree& tree) {
    std::vector<LampSlot> out;
    for (const auto& [object, top] : partsOnBody(tree)) {
        if (!tree.objects[object].mesh)
            continue;
        const Material material = materialOf(model, tree.objects[object]);
        if (!material.unlit)
            out.push_back({object, keysUpTo(tree, object, top), lowerCase(material.name)});
    }
    return out;
}

std::vector<std::size_t> slotsOf(const std::vector<LampSlot>& slots, const std::vector<std::string>& nodes,
                                 const std::vector<std::string>& materials) {
    std::vector<std::string> nodeKeys;
    for (const std::string& name : nodes)
        for (std::string& key : nameKeys(trimmed(name)))
            nodeKeys.push_back(std::move(key));
    std::vector<std::string> materialKeys;
    for (const std::string& name : materials)
        if (std::string key = lowerCase(trimmed(name)); !key.empty())
            materialKeys.push_back(std::move(key));
    std::vector<std::size_t> both;
    std::vector<std::size_t> either;
    for (std::size_t i = 0; i < slots.size(); i++) {
        const bool byNode = std::ranges::any_of(nodeKeys, [&](const std::string& key) {
            return std::ranges::find(slots[i].keys, key) != slots[i].keys.end();
        });
        const bool byMaterial = std::ranges::find(materialKeys, slots[i].material) != materialKeys.end();
        if (byNode && byMaterial)
            both.push_back(i);
        if (byNode || byMaterial)
            either.push_back(i);
    }
    return both.empty() ? either : both;
}

bool onSteeringWheel(const ThreeTree& tree, std::size_t object) {
    for (std::optional<std::size_t> at = object; at; at = tree.objects[*at].parent)
        if (tree.objects[*at].name == "STEER" || tree.objects[*at].name == "STEER_BASE")
            return true;
    return false;
}

bool hasWord(const std::string& name, const std::regex& what) {
    return std::regex_search(name, what);
}

} // namespace lcd
