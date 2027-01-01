#include "render/road_beams.hpp"

#include <algorithm>
#include <iterator>
#include <utility>

namespace lcd {

namespace {

/// Cars farther away than this light nothing that is worth the cost (m)
constexpr double kReach = 260.0;

} // namespace

std::vector<RoadBeam> nearestBeams(std::span<const RoadBeam> beams, const Vector3& eye, std::size_t most) {
    std::vector<std::pair<double, const RoadBeam*>> near;
    for (const RoadBeam& beam : beams)
        if (const double way = length(beam.at - eye); way <= kReach)
            near.emplace_back(way, &beam);
    std::ranges::stable_sort(near, {}, &std::pair<double, const RoadBeam*>::first);
    near.resize(std::min({near.size(), most, kMostOthersBeams}));
    std::vector<RoadBeam> out;
    out.reserve(near.size());
    std::ranges::transform(near, std::back_inserter(out), [](const auto& beam) { return *beam.second; });
    return out;
}

} // namespace lcd
