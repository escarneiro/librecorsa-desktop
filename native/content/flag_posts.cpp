#include "content/flag_posts.hpp"

#include "content/three_tree.hpp"
#include "core/jsmath.hpp"
#include "sim/lap_ring.hpp"

#include <algorithm>
#include <cmath>
#include <optional>
#include <regex>
#include <utility>

namespace lcd {

namespace {

/// Norisring's, the Sachsenring's and Istanbul's
bool isLight(const std::string& material) {
    static const std::regex light("^yellowflagmonitor_lites$|^fiadigiflag$|^lg_marshal_light_a$",
                                  std::regex::ECMAScript | std::regex::icase | std::regex::optimize);
    return std::regex_search(material, light);
}

std::vector<FlagPost> lightsOf(const std::vector<ModelPiece>& pieces, const Track& track) {
    // So far before its glass, never under it (m)
    constexpr double kBefore = 0.004;
    constexpr double kSquare = 6.0;
    constexpr double kFarthest = 120.0;
    std::vector<FlagPost> out;
    for (TriangleHeap& heap : heapsOf(pieces, kSquare)) {
        const Track::Projection beside = track.project(heap.foot.x, heap.foot.z);
        if (std::abs(beside.lateral) > kFarthest)
            continue;
        FlagPost& post =
            out.emplace_back(FlagPost{
                .s = beside.s, .right = beside.lateral >= 0.0, .light = {}, .foot = heap.foot});
        for (Triangle& triangle : heap.triangles) {
            // In 32 bits, as the web keeps them
            for (Vector3& corner : triangle)
                corner = {static_cast<float>(corner.x), static_cast<float>(corner.y),
                          static_cast<float>(corner.z)};
            const Vector3 away = cross(triangle[1] - triangle[0], triangle[2] - triangle[0]);
            const double squared = dot(away, away);
            if (squared < 1e-12)
                continue;
            for (Vector3& corner : triangle)
                corner = corner + away * (1.0 / std::sqrt(squared)) * kBefore;
            post.light.push_back(triangle);
        }
    }
    return out;
}

/// Behind the barrier, or a little past the road's edge where that is far; none on the road, or without ground
std::optional<Vector3> footOf(const MarshalStation& station, const Track& track, Ground* ground) {
    constexpr double kBehindWall = 1.2;
    constexpr double kPastEdge = 5.0;
    constexpr double kMostPast = 10.0;
    constexpr double kFarther = 2.0;
    const TrackSample at = track.sampleAt(station.s);
    const double edge = at.width / 2.0;
    const double wall = station.right ? at.wall.right : at.wall.left;
    double away = js::min(wall > edge ? wall + kBehindWall : edge + kPastEdge, edge + kMostPast);
    for (int tries = 0; tries < 4; tries++, away += kFarther) {
        const double side = station.right ? 1.0 : -1.0;
        const double x = at.position.x + at.binormal.x * away * side;
        const double z = at.position.z + at.binormal.z * away * side;
        if (ground == nullptr)
            return Vector3{x, at.position.y, z};
        GroundHit hit;
        if (!ground->at({x, z}, at.position.y + 6.0, hit))
            return std::nullopt;
        if (hit.surface != Surface::Road)
            return Vector3{x, hit.height, z};
    }
    return std::nullopt;
}

} // namespace

std::vector<FlagPost> placeFlagPosts(const Model& model, const Track& track, Ground* ground) {
    // Fewer posts than this are a lone hut
    constexpr std::size_t kLeastPosts = 4;
    // Between two on one side of the road, and from where one is looked at (m)
    constexpr double kApart = 60.0;
    constexpr double kSeenFrom = 40.0;
    std::vector<ModelPiece> lights;
    std::vector<ModelPiece> posts;
    const ThreeTree tree = threeTree(model, "CircuitTrack");
    tree.traverse([&](std::size_t at) {
        const ThreeObject& object = tree.objects[at];
        if (!object.mesh || !object.node)
            return;
        const MeshPart& part = model.meshes[*object.mesh].parts[object.part];
        if (!part.material)
            return;
        const std::string& name = model.materials[*part.material].name;
        const ModelPiece piece{&part, object.world, *object.node};
        if (isLight(name))
            lights.push_back(piece);
        if (isMarshalPost(name))
            posts.push_back(piece);
    });
    if (std::vector<FlagPost> own = lightsOf(lights, track); !own.empty())
        return own;

    std::vector<MarshalStation> stations = postsOf(posts, track);
    if (stations.size() < kLeastPosts && ground != nullptr)
        stations = stationsAlong(track, *ground);
    std::ranges::stable_sort(stations, {}, &MarshalStation::s);
    std::vector<FlagPost> out;
    for (const MarshalStation& station : stations) {
        if (std::ranges::any_of(out, [&](const FlagPost& other) {
                return other.right == station.right &&
                       std::abs(wrapHalf(station.s - other.s, track.length())) < kApart;
            }))
            continue;
        const std::optional<Vector3> foot = footOf(station, track, ground);
        if (!foot)
            continue;
        const Vector3 seen =
            track.sampleAt(std::fmod(station.s - kSeenFrom + track.length(), track.length())).position;
        out.push_back({.s = station.s,
                       .right = station.right,
                       .light = {},
                       .foot = *foot,
                       .yaw = js::atan2(seen.x - foot->x, seen.z - foot->z)});
    }
    return out;
}

} // namespace lcd
