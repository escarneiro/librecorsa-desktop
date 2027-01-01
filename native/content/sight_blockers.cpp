#include "content/sight_blockers.hpp"

#include "content/three_tree.hpp"

namespace lcd {

namespace {

/// More of it than this is seen
constexpr double kAllButClear = 0.2;

bool blocks(const Model& model, const MeshPart& part) {
    if (part.drifting)
        return false;
    if (!part.material)
        return true;
    const Material& material = model.materials[*part.material];
    return material.alphaMode != AlphaMode::Blend || !(material.baseColor[3] < kAllButClear);
}

/// As `Vector3.applyMatrix4`, whose places the web keeps in 32 bits
std::array<float, 3> placed(const std::array<float, 3>& at, const Matrix& to) {
    const double x = static_cast<double>(at[0]), y = static_cast<double>(at[1]),
                 z = static_cast<double>(at[2]);
    const double w = 1.0 / (to[3] * x + to[7] * y + to[11] * z + to[15]);
    return {static_cast<float>((to[0] * x + to[4] * y + to[8] * z + to[12]) * w),
            static_cast<float>((to[1] * x + to[5] * y + to[9] * z + to[13]) * w),
            static_cast<float>((to[2] * x + to[6] * y + to[10] * z + to[14]) * w)};
}

} // namespace

std::vector<SightTriangle> sightBlockers(const Model& circuit) {
    const ThreeTree tree = threeTree(circuit, "");
    std::vector<bool> hidden(tree.objects.size());
    std::vector<SightTriangle> out;
    // Each one comes after what it hangs from
    for (std::size_t i = 0; i < tree.objects.size(); i++) {
        const ThreeObject& object = tree.objects[i];
        hidden[i] =
            (object.parent && hidden[*object.parent]) || (object.node && circuit.nodes[*object.node].hidden);
        if (hidden[i] || !object.mesh)
            continue;
        const MeshPart& part = circuit.meshes[*object.mesh].parts[object.part];
        if (!blocks(circuit, part))
            continue;
        const bool twoSided = part.material && circuit.materials[*part.material].doubleSided;
        std::vector<std::array<float, 3>> places;
        places.reserve(part.vertices.size());
        for (const Vertex& vertex : part.vertices)
            places.push_back(placed(vertex.position, object.world));
        for (std::size_t t = 0; t + 2 < part.indices.size(); t += 3) {
            const auto [a, b, c] =
                std::array{places[part.indices[t]], places[part.indices[t + 1]], places[part.indices[t + 2]]};
            out.push_back({{a[0], a[1], a[2], b[0], b[1], b[2], c[0], c[1], c[2]}, twoSided});
        }
    }
    return out;
}

} // namespace lcd
