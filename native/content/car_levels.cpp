#include "content/car_levels.hpp"

#include <meshoptimizer.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <future>
#include <limits>
#include <thread>
#include <utility>

namespace lcd {

namespace {

// The web's, for the middle distance
constexpr std::size_t kFewTriangles = 800;
constexpr double kBodyShare = 0.22;
constexpr double kTyreShare = 0.30;
constexpr std::size_t kLeastTriangles = 90;
/// Of the part's size
constexpr float kMiddleError = 0.035F;
/// It has to save at least this share
constexpr double kWorthIt = 0.15;

/// Where every triangle has vertices of its own, as some converted cars' have, that rule keeps them all. These
/// may then go across such seams, but no farther off than this (of the car's size: some 12 mm)
constexpr double kSeamedError = 0.0025;

// And for the far one: of the whole car. What is smaller than the error isn't there at all.
constexpr std::size_t kFarTriangles = 5000;
constexpr double kFarError = 0.02;

const float* placesOf(const MeshPart& part) {
    return part.vertices.front().position.data();
}

bool worthIt(const MeshPart& part, const std::vector<std::uint32_t>& left) {
    return !left.empty() && static_cast<double>(left.size()) <
                                static_cast<double>(part.indices.size()) * (1.0 - kWorthIt);
}

/// How many to keep in the middle distance; none for a part that has few as it is
std::optional<std::size_t> wantedOf(const MeshPart& part, double share) {
    const std::size_t triangles = part.indices.size() / 3;
    if (triangles < kFewTriangles)
        return std::nullopt;
    return std::max(kLeastTriangles,
                    static_cast<std::size_t>(std::floor(static_cast<double>(triangles) * share)));
}

/// How wide a part is
double sizeOf(const MeshPart& part) {
    double most = 0.0;
    for (std::size_t i = 0; i < 3; i++) {
        const auto [low, high] =
            std::ranges::minmax(part.vertices, {}, [i](const Vertex& v) { return v.position[i]; });
        most = std::max(most, double{high.position[i]} - double{low.position[i]});
    }
    return most;
}

std::vector<std::uint32_t> simplified(const MeshPart& part, std::size_t triangles, float error,
                                      unsigned int options) {
    std::vector<std::uint32_t> out(part.indices.size());
    out.resize(meshopt_simplify(out.data(), part.indices.data(), part.indices.size(), placesOf(part),
                                part.vertices.size(), sizeof(Vertex),
                                std::min(triangles * 3, part.indices.size()), error, options, nullptr));
    return out;
}

/// Where a mesh is drawn first, and how much larger than it is
struct Use {
    bool tyre = false;
    double scale = 1.0;
};

double scaleOf(const Matrix& m) {
    double most = 0.0;
    for (std::size_t axis = 0; axis < 12; axis += 4)
        most = std::max(most, std::hypot(m[axis], m[axis + 1], m[axis + 2]));
    return most > 0.0 ? most : 1.0;
}

struct Box {
    std::array<double, 3> low;
    std::array<double, 3> high;
    Box() {
        low.fill(std::numeric_limits<double>::infinity());
        high.fill(-std::numeric_limits<double>::infinity());
    }
    void add(const Vector3& v) {
        const std::array at{v.x, v.y, v.z};
        for (std::size_t i = 0; i < 3; i++) {
            low[i] = std::min(low[i], at[i]);
            high[i] = std::max(high[i], at[i]);
        }
    }
    double size() const {
        double most = 0.0;
        for (std::size_t i = 0; i < 3; i++)
            most = std::max(most, high[i] - low[i]);
        return most;
    }
};

} // namespace

std::optional<std::vector<std::uint32_t>> plainer(const MeshPart& part, double share) {
    const std::optional<std::size_t> wanted = wantedOf(part, share);
    if (!wanted)
        return std::nullopt;
    std::vector<std::uint32_t> out = simplified(part, *wanted, kMiddleError, 0);
    if (!worthIt(part, out))
        return std::nullopt;
    return out;
}

CarLevels carLevels(const Model& model) {
    std::vector<std::optional<Use>> uses(model.meshes.size());
    const std::vector<Matrix> places = model.worldMatrices();
    Box car;
    std::size_t all = 0;
    for (std::size_t n = 0; n < model.nodes.size(); n++) {
        const Node& node = model.nodes[n];
        if (!node.mesh)
            continue;
        const Mesh& mesh = model.meshes[*node.mesh];
        if (!uses[*node.mesh])
            uses[*node.mesh] = Use{node.name.ends_with("_TYRE"), scaleOf(places[n])};
        for (const MeshPart& part : mesh.parts) {
            all += part.indices.size() / 3;
            for (const Vertex& v : part.vertices)
                car.add(transformed({v.position[0], v.position[1], v.position[2]}, places[n]));
        }
    }

    CarLevels out;
    struct Job {
        std::size_t mesh;
        std::size_t part;
    };
    std::vector<Job> jobs;
    for (std::size_t m = 0; m < model.meshes.size(); m++) {
        out.meshes.emplace_back(model.meshes[m].parts.size());
        for (std::size_t p = 0; p < model.meshes[m].parts.size(); p++)
            if (uses[m] && !model.meshes[m].parts[p].indices.empty())
                jobs.push_back({m, p});
    }
    const double error = kFarError * car.size();
    const auto work = [&](std::size_t first, std::size_t step) {
        for (std::size_t j = first; j < jobs.size(); j += step) {
            const Job& job = jobs[j];
            const MeshPart& part = model.meshes[job.mesh].parts[job.part];
            const Use& use = *uses[job.mesh];
            CarLevels::Part& made = out.meshes[job.mesh][job.part];
            const double share = use.tyre ? kTyreShare : kBodyShare;
            made.middle = plainer(part, share);
            if (const auto wanted = wantedOf(part, share); wanted && !made.middle) {
                std::vector<std::uint32_t> left =
                    simplified(part, *wanted, static_cast<float>(kSeamedError * car.size() / use.scale),
                               meshopt_SimplifyPermissive | meshopt_SimplifyErrorAbsolute);
                if (worthIt(part, left))
                    made.middle = std::move(left);
            }
            if (sizeOf(part) * use.scale < error)
                continue;
            const std::size_t triangles = part.indices.size() / 3;
            made.far = simplified(
                part, triangles * kFarTriangles / std::max(all, kFarTriangles),
                static_cast<float>(error / use.scale),
                meshopt_SimplifyPrune | meshopt_SimplifyPermissive | meshopt_SimplifyErrorAbsolute);
        }
    };
    const std::size_t hands = std::clamp(std::thread::hardware_concurrency(), 1U, 8U);
    std::vector<std::future<void>> others;
    for (std::size_t i = 1; i < hands; i++)
        others.push_back(std::async(std::launch::async, work, i, hands));
    work(0, hands);
    for (std::future<void>& other : others)
        other.get();
    return out;
}

LevelSizes sizesOf(const Model& model, const CarLevels& levels) {
    LevelSizes out;
    for (const Node& node : model.nodes) {
        if (!node.mesh)
            continue;
        for (std::size_t p = 0; p < model.meshes[*node.mesh].parts.size(); p++) {
            const std::size_t whole = model.meshes[*node.mesh].parts[p].indices.size() / 3;
            const CarLevels::Part& part = levels.meshes[*node.mesh][p];
            out.whole += whole;
            out.middle += part.middle ? part.middle->size() / 3 : whole;
            out.far += part.far.size() / 3;
        }
    }
    return out;
}

} // namespace lcd
