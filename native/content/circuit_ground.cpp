#include "content/circuit_ground.hpp"

#include "content/three_tree.hpp"

namespace lcd {

namespace {

using Json = nlohmann::json;

constexpr const char* kRoadCollider = "Track_Collider_Road";

std::optional<Surface> surfaceOf(const Json& userData) {
    const auto found = userData.find("surface");
    if (found == userData.end() || !found->is_string())
        return std::nullopt;
    return surfaceNamed(found->get<std::string>());
}

std::optional<double> numberOf(const Json& userData, const char* key) {
    const auto found = userData.find(key);
    if (found == userData.end() || !found->is_number())
        return std::nullopt;
    return found->get<double>();
}

/// Only the value true
bool isTrue(const Json& userData, const char* key) {
    const auto found = userData.find(key);
    return found != userData.end() && found->is_boolean() && found->get<bool>();
}

GroundLayer layerOf(const Model& model, const ThreeTree& tree, std::size_t source, bool roadCollider) {
    const ThreeObject& object = tree.objects[source];
    const Json& userData = object.userData;
    GroundLayer layer;
    layer.name = object.name;
    layer.surface = surfaceOf(userData);
    layer.grip = numberOf(userData, "grip");
    layer.highest = numberOf(userData, "maxRiseM");
    layer.textureLength = numberOf(userData, "uvScaleM").value_or(6.0);
    layer.coarseRoad = roadCollider;
    layer.overrides = isTrue(userData, "overrideGround");
    layer.fallback = isTrue(userData, "fallbackGround");
    tree.traverse(source, [&](std::size_t at) {
        const ThreeObject& o = tree.objects[at];
        if (!o.mesh)
            return;
        const MeshPart& part = model.meshes[*o.mesh].parts[o.part];
        for (std::size_t i = 0; i + 2 < part.indices.size(); i += 3)
            for (std::size_t k = 0; k < 3; k++) {
                const Vertex& v = part.vertices[part.indices[i + k]];
                layer.corners.push_back(transformed({v.position[0], v.position[1], v.position[2]}, o.world));
                layer.texture.push_back(v.uv);
            }
    });
    return layer;
}

} // namespace

std::optional<std::vector<GroundLayer>> modelGroundLayers(const Model& model) {
    // The web names the loaded scene so before it reads it
    const ThreeTree tree = threeTree(model, "CircuitTrack");
    std::optional<std::size_t> road;
    std::vector<std::size_t> sources;
    tree.traverse([&](std::size_t at) {
        const ThreeObject& object = tree.objects[at];
        if (object.name == kRoadCollider)
            road = at;
        else if (surfaceOf(object.userData) && !jsTruthy(object.userData, "collider"))
            sources.push_back(at);
    });
    if (!road)
        return std::nullopt;
    std::vector<GroundLayer> layers;
    layers.push_back(layerOf(model, tree, *road, true));
    for (const std::size_t source : sources)
        layers.push_back(layerOf(model, tree, source, false));
    return layers;
}

} // namespace lcd
