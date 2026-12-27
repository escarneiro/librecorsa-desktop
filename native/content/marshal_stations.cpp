#include "content/marshal_stations.hpp"

#include "core/jsmath.hpp"

#include <cmath>
#include <limits>
#include <map>
#include <optional>
#include <regex>
#include <utility>

namespace lcd {

std::vector<TriangleHeap> heapsOf(const std::vector<ModelPiece>& pieces, double size) {
    using Square = std::pair<double, double>;
    struct Heap {
        double x = 0.0;
        double z = 0.0;
        double lowest = std::numeric_limits<double>::infinity();
        std::vector<Triangle> triangles;
        bool seen = false;
    };
    std::map<Square, Heap> squares;
    std::vector<Square> order;
    for (const ModelPiece& piece : pieces) {
        const bool turned = piece.turned();
        piece.each([&](const Vector3& a, const Vector3& b, const Vector3& c) {
            const double x = (a.x + b.x + c.x) / 3.0;
            const double z = (a.z + b.z + c.z) / 3.0;
            const Square square(std::floor(x / size), std::floor(z / size));
            const auto [at, isNew] = squares.try_emplace(square);
            if (isNew)
                order.push_back(square);
            Heap& heap = at->second;
            heap.x += x;
            heap.z += z;
            heap.lowest = js::min(heap.lowest, js::min(js::min(a.y, b.y), c.y));
            heap.triangles.push_back(turned ? Triangle{a, c, b} : Triangle{a, b, c});
        });
    }
    std::vector<TriangleHeap> out;
    for (const Square& first : order) {
        if (squares[first].seen)
            continue;
        squares[first].seen = true;
        std::vector<Square> next{first};
        Heap all;
        while (!next.empty()) {
            const Square square = next.back();
            next.pop_back();
            const Heap& heap = squares[square];
            all.x += heap.x;
            all.z += heap.z;
            all.lowest = js::min(all.lowest, heap.lowest);
            all.triangles.insert(all.triangles.end(), heap.triangles.begin(), heap.triangles.end());
            for (double dx = -1.0; dx <= 1.0; dx++)
                for (double dz = -1.0; dz <= 1.0; dz++) {
                    const Square beside(square.first + dx, square.second + dz);
                    if (const auto at = squares.find(beside); at != squares.end() && !at->second.seen) {
                        at->second.seen = true;
                        next.push_back(beside);
                    }
                }
        }
        const auto count = static_cast<double>(all.triangles.size());
        out.push_back({{all.x / count, all.lowest, all.z / count}, std::move(all.triangles)});
    }
    return out;
}

bool isMarshalPost(const std::string& material) {
    static const std::regex post(
        "marshal.?(post|hut|box|orange)|marshbox|^marshh$|^marsh stand$|marshalhutt|v\\d+b_marshal",
        std::regex::ECMAScript | std::regex::icase | std::regex::optimize);
    return std::regex_search(material, post);
}

std::vector<MarshalStation> postsOf(const std::vector<ModelPiece>& pieces, const Track& track) {
    constexpr double kSquare = 6.0;
    constexpr double kFarthest = 120.0;
    std::vector<MarshalStation> out;
    for (const TriangleHeap& heap : heapsOf(pieces, kSquare)) {
        const Track::Projection beside = track.project(heap.foot.x, heap.foot.z);
        const Vector3& road = beside.sample.position;
        if (std::abs(beside.lateral) <= kFarthest)
            out.push_back({.foot = heap.foot,
                           .yaw = js::atan2(road.x - heap.foot.x, road.z - heap.foot.z),
                           .s = beside.s,
                           .right = beside.lateral >= 0.0});
    }
    return out;
}

std::vector<MarshalStation> stationsAlong(const Track& track, Ground& ground) {
    std::vector<MarshalStation> out;
    const double step = js::max(250.0, track.length() / 24.0);
    double side = 1.0;
    for (double s = step * 0.5; s < track.length(); s += step, side = -side) {
        const TrackSample sample = track.sampleAt(s);
        const double away = sample.width / 2.0 + (side > 0.0 ? sample.wall.right : sample.wall.left) + 2.5;
        const double x = sample.position.x + sample.binormal.x * away * side;
        const double z = sample.position.z + sample.binormal.z * away * side;
        GroundHit hit;
        if (!ground.at({x, z}, sample.position.y + 6.0, hit) || hit.surface == Surface::Road)
            continue;
        out.push_back({.foot = {x, hit.height, z},
                       .yaw = js::atan2(sample.position.x - x, sample.position.z - z),
                       .s = s,
                       .right = side > 0.0});
    }
    return out;
}

} // namespace lcd
