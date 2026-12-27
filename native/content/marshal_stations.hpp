#pragma once

#include "content/model.hpp"
#include "sim/ground.hpp"
#include "sim/track.hpp"

#include <array>
#include <cstddef>
#include <string>
#include <vector>

/// Where marshals stand round a circuit (the web's `marshal-stations.ts`)
namespace lcd {

using Triangle = std::array<Vector3, 3>;

/// One material's triangles of a node, in the world
struct ModelPiece {
    const MeshPart* part;
    Matrix world;
    std::size_t node;

    /// Whether it is drawn as in a mirror
    bool turned() const { return dot(column(world, 0), cross(column(world, 1), column(world, 2))) < 0.0; }
    std::size_t triangles() const { return part->indices.size() / 3; }

    template <typename Visit> void each(Visit visit) const {
        const auto corner = [&](std::size_t i) {
            const std::array<float, 3>& p = part->vertices[part->indices[i]].position;
            return transformed({p[0], p[1], p[2]}, world);
        };
        for (std::size_t t = 0; t < triangles(); t++) {
            const Vector3 a = corner(3 * t);
            const Vector3 b = corner(3 * t + 1);
            visit(a, b, corner(3 * t + 2));
        }
    }
};

/// The triangles that stand together: those in squares of the ground that touch
struct TriangleHeap {
    /// In the middle of them, at their lowest
    Vector3 foot;
    /// Facing the side of their material, also in a mirrored node
    std::vector<Triangle> triangles;
};
/// @param size of a square (m)
std::vector<TriangleHeap> heapsOf(const std::vector<ModelPiece>& pieces, double size);

struct MarshalStation {
    Vector3 foot;
    /// Towards the road, about the vertical (rad)
    double yaw = 0.0;
    /// Of the road beside it (m)
    double s = 0.0;
    bool right = false;
};

/// A material's name is a marshal post's, hut's or box's
bool isMarshalPost(const std::string& material);
/// The posts that these are; one that is far from the road isn't of this circuit
std::vector<MarshalStation> postsOf(const std::vector<ModelPiece>& pieces, const Track& track);
/// Along a lap without posts: on both sides in turn, behind the barrier or the run-off
std::vector<MarshalStation> stationsAlong(const Track& track, Ground& ground);

} // namespace lcd
