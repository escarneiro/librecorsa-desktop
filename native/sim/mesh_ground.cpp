#include "sim/mesh_ground.hpp"

#include "core/exact_math.hpp"
#include "core/jsmath.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <numbers>
#include <unordered_map>

namespace lcd {

namespace {

constexpr double kInfinity = std::numeric_limits<double>::infinity();

/// How close in height (m) two surfaces are one
constexpr double kSame = 0.05;
/// Ground further than this over a layer that overrides it is another level: a bridge
constexpr double kOverrideReach = 1.0;
/// A fallback layer counts with no ground within this under it
constexpr double kFallbackReach = 1.0;
/// The coarse road counts with the finer one further than this under it: it is under a bridge
constexpr double kCoarseReach = 0.5;
/// A kerb higher than this over the ground isn't one
constexpr double kTallestKerb = 0.6;
/// How flat a triangle must be: its normal's height
constexpr double kFlattest = 0.2;
/// Corners this near to each other (1/m) share a normal, unless the edge between them is sharp: the cosine
constexpr double kWeldsPerMetre = 100.0;
constexpr double kSharp = 0.86;
/// How far outside a triangle (m) a place it still covers can be
constexpr double kMargin = 1e-3;
/// Surfaces kept to find the name of the ground
constexpr std::size_t kNamed = 32;
constexpr std::size_t kMostPlaces = 8;

bool isRaised(Surface surface) {
    return surface == Surface::Kerb || surface == Surface::Sausage;
}

std::array<float, 3> narrow(const Vector3& v) {
    return {static_cast<float>(v.x), static_cast<float>(v.y), static_cast<float>(v.z)};
}

/// Out of the top of the triangle; nothing when it has no area
std::optional<Vector3> upwards(const Vector3& a, const Vector3& b, const Vector3& c) {
    Vector3 normal = cross(b - a, c - a);
    const double size = js::hypot(normal.x, normal.y, normal.z);
    // Also when it isn't a number
    if (!(size >= 1e-9))
        return std::nullopt;
    if (normal.y < 0.0)
        normal = {-normal.x, -normal.y, -normal.z};
    return Vector3{normal.x / size, normal.y / size, normal.z / size};
}

} // namespace

struct MeshGround::Candidate {
    double height = -kInfinity;
    double u = 0.0;
    double v = 0.0;
    std::uint32_t triangle = 0;
    bool found = false;

    void raiseTo(const Candidate& other) {
        if (other.height > height)
            *this = other;
    }
};

/// The highest triangles at a place, by what they are
struct MeshGround::Candidates {
    Candidate coarse, kerb, any, drivable, overriding, fallback;
    struct Named {
        double height;
        std::uint32_t triangle;
    };
    /// The surfaces with a name, in the order they come
    std::array<Named, kNamed> named;
    std::size_t namedCount = 0;
};

MeshGround::MeshGround(const std::vector<GroundLayer>& layers, const SurfaceTable& surfaces, bool fitted)
    : fitted_(fitted), tallestKerb_(surfaces[Surface::Kerb].highest) {
    std::vector<Vector3> corners;
    for (const GroundLayer& from : layers) {
        const Surface surface = from.surface.value_or(Surface::Road);
        SurfaceTraits traits = surfaces[surface];
        if (from.highest)
            traits.highest = *from.highest;
        const bool bumpy = !from.coarseRoad && traits.bumpHeight > 0.0 && traits.bumpLength > 0.0 &&
                           from.textureLength > 0.0;
        const bool drivable = from.surface && !isRaised(surface) && (surface != Surface::Grass || fitted);
        const auto layer = static_cast<std::uint32_t>(layers_.size());
        layers_.push_back({.name = from.name,
                           .surface = surface,
                           .grip = from.grip && surface != Surface::Runoff ? *from.grip : traits.grip,
                           .traits = traits,
                           .raised = isRaised(surface),
                           .named = from.surface.has_value(),
                           .drivable = drivable,
                           .coarseRoad = from.coarseRoad,
                           .overrides = from.overrides,
                           .fallback = from.fallback,
                           .pitMargin = from.name == kPitMarginName,
                           .textureLength = bumpy ? from.textureLength : 0.0});
        for (std::size_t i = 0; i + 2 < from.corners.size(); i += 3) {
            Triangle triangle{.corners = {}, .layer = layer, .ignored = true};
            Skin skin;
            for (std::size_t k = 0; k < 3; k++) {
                corners.push_back(from.corners[i + k]);
                triangle.corners[k] = narrow(from.corners[i + k]);
                if (i + k < from.texture.size())
                    skin.texture[k] = from.texture[i + k];
            }
            triangles_.push_back(triangle);
            skins_.push_back(skin);
        }
    }
    shape(corners);
}

/// The normals and the grid, from the corners before they were rounded
void MeshGround::shape(const std::vector<Vector3>& corners) {
    const std::size_t count = triangles_.size();
    std::vector<std::array<float, 3>> flat(count);
    std::vector<std::optional<LevelBox>> boxes(count);
    double lowX = kInfinity;
    double lowZ = kInfinity;
    double highZ = -kInfinity;
    for (std::size_t t = 0; t < count; t++) {
        const Vector3* const at = &corners[3 * t];
        const std::optional<Vector3> normal = upwards(at[0], at[1], at[2]);
        if (!normal || !(normal->y > kFlattest))
            continue;
        triangles_[t].ignored = false;
        flat[t] = narrow(*normal);
        boxes[t] = {std::min({at[0].x, at[1].x, at[2].x}), std::min({at[0].z, at[1].z, at[2].z}),
                    std::max({at[0].x, at[1].x, at[2].x}), std::max({at[0].z, at[1].z, at[2].z})};
        lowX = std::min(lowX, boxes[t]->lowX);
        lowZ = std::min(lowZ, boxes[t]->lowZ);
        highZ = std::max(highZ, boxes[t]->highZ);
    }
    // First, as it refuses ground that is too large for what follows
    grid_.emplace(boxes);

    // Each corner's normal is the sum of those of the triangles that meet there, within its layer
    struct Corner {
        std::uint32_t layer;
        std::int64_t x, z;
        bool operator==(const Corner&) const = default;
    };
    struct HashCorner {
        std::size_t operator()(const Corner& c) const {
            const auto x = static_cast<std::uint64_t>(c.x);
            const auto z = static_cast<std::uint64_t>(c.z);
            return static_cast<std::size_t>(
                ((x * 0x9e3779b97f4a7c15U) ^ (z + c.layer)) * 0xff51afd7ed558ccdU >> 7);
        }
    };
    std::unordered_map<Corner, std::size_t, HashCorner> welded;
    std::vector<Vector3> sums;
    std::vector<std::size_t> sumOf(3 * count);
    const auto wide = [](const std::array<float, 3>& v) { return Vector3{v[0], v[1], v[2]}; };
    for (std::size_t t = 0; t < count; t++) {
        if (triangles_[t].ignored)
            continue;
        for (std::size_t k = 3 * t; k < 3 * t + 3; k++) {
            const Corner corner{triangles_[t].layer,
                                static_cast<std::int64_t>(js::round((corners[k].x - lowX) * kWeldsPerMetre)),
                                static_cast<std::int64_t>(js::round((corners[k].z - lowZ) * kWeldsPerMetre))};
            const auto [entry, isNew] = welded.try_emplace(corner, sums.size());
            if (isNew)
                sums.emplace_back();
            sumOf[k] = entry->second;
            sums[entry->second] += wide(flat[t]);
        }
    }
    for (Vector3& sum : sums) {
        const double size = js::hypot(sum.x, sum.y, sum.z);
        sum = {sum.x / size, sum.y / size, sum.z / size};
    }
    for (std::size_t t = 0; t < count; t++) {
        if (triangles_[t].ignored)
            continue;
        for (std::size_t k = 0; k < 3; k++) {
            const Vector3& smooth = sums[sumOf[3 * t + k]];
            skins_[t].normals[k] = dot(wide(flat[t]), smooth) > kSharp ? narrow(smooth) : flat[t];
        }
    }

    // The finer cells are for the rounded corners, which is what places are compared with
    for (std::size_t t = 0; t < count; t++) {
        if (!boxes[t])
            continue;
        const auto& [a, b, c] = triangles_[t].corners;
        boxes[t] = {std::min({a[0], b[0], c[0]}) - kMargin, std::min({a[2], b[2], c[2]}) - kMargin,
                    std::max({a[0], b[0], c[0]}) + kMargin, std::max({a[2], b[2], c[2]}) + kMargin};
    }
    grid_->splitBusyCells(boxes);
}

void MeshGround::offer(Candidates& candidates, std::uint32_t triangle, double u, double v,
                       double height) const {
    const Layer& layer = layerOf(triangle);
    const Candidate candidate{height, u, v, triangle, true};
    if (layer.fallback) {
        candidates.fallback.raiseTo(candidate);
        return;
    }
    if (layer.overrides)
        candidates.overriding.raiseTo(candidate);
    if (layer.coarseRoad) {
        candidates.coarse.raiseTo(candidate);
        return;
    }
    if (layer.raised)
        candidates.kerb.raiseTo(candidate);
    candidates.any.raiseTo(candidate);
    if (layer.drivable)
        candidates.drivable.raiseTo(candidate);
    if (layer.named && candidates.namedCount < kNamed)
        candidates.named[candidates.namedCount++] = {height, triangle};
}

namespace {

/// Where a vertical line meets a triangle, for several lines in turn
class Crossing {
public:
    explicit Crossing(const std::array<std::array<float, 3>, 3>& corners)
        : ax_(corners[0][0]), ay_(corners[0][1]), az_(corners[0][2]), by_(corners[1][1]), cy_(corners[2][1]),
          v0x_(corners[1][0] - ax_), v0z_(corners[1][2] - az_), v1x_(corners[2][0] - ax_),
          v1z_(corners[2][2] - az_), area_(v0x_ * v1z_ - v1x_ * v0z_) {}

    bool hasArea() const { return !(std::abs(area_) < 1e-12); }

    /// False when the place is outside it
    bool at(GroundPoint place) {
        const double px = place.x - ax_;
        const double pz = place.z - az_;
        u = (px * v1z_ - v1x_ * pz) / area_;
        v = (v0x_ * pz - px * v0z_) / area_;
        if (u < -1e-6 || v < -1e-6 || u + v > 1.0 + 1e-6)
            return false;
        height = ay_ + u * (by_ - ay_) + v * (cy_ - ay_);
        return true;
    }

    double u = 0.0;
    double v = 0.0;
    double height = 0.0;

private:
    double ax_, ay_, az_, by_, cy_;
    double v0x_, v0z_, v1x_, v1z_;
    double area_;
};

} // namespace

MeshGround::Candidates MeshGround::scan(GroundPoint place, double from) const {
    Candidates candidates;
    for (const std::uint32_t t : grid_->at(place.x, place.z)) {
        Crossing crossing(triangles_[t].corners);
        if (crossing.hasArea() && crossing.at(place) && !(crossing.height > from))
            offer(candidates, t, crossing.u, crossing.v, crossing.height);
    }
    return candidates;
}

bool MeshGround::at(GroundPoint place, double from, GroundHit& hit) {
    return resolve(scan(place, from), hit, true, true);
}

bool MeshGround::withoutKerbs(GroundPoint place, double from, GroundHit& hit) const {
    return resolve(scan(place, from), hit, true, false);
}

/// The places in one cell share one pass over its triangles, which is most of the work
unsigned MeshGround::atEach(std::span<const GroundPoint> places, double from, std::span<GroundHit> hits,
                            std::size_t full) {
    if (places.size() > kMostPlaces)
        return Ground::atEach(places, from, hits, full);
    std::array<std::optional<std::size_t>, kMostPlaces> cells;
    unsigned pending = 0;
    for (std::size_t i = 0; i < places.size(); i++) {
        cells[i] = grid_->cellAt(places[i].x, places[i].z);
        if (cells[i])
            pending |= 1u << i;
    }
    std::array<Candidates, kMostPlaces> candidates;
    unsigned found = 0;
    while (pending != 0) {
        const std::size_t cell = *cells[static_cast<std::size_t>(std::countr_zero(pending))];
        std::array<std::size_t, kMostPlaces> group;
        std::size_t size = 0;
        LevelBox box{kInfinity, kInfinity, -kInfinity, -kInfinity};
        for (std::size_t i = 0; i < places.size(); i++) {
            if ((pending & (1u << i)) == 0 || *cells[i] != cell)
                continue;
            pending &= ~(1u << i);
            group[size++] = i;
            box = {std::min(box.lowX, places[i].x), std::min(box.lowZ, places[i].z),
                   std::max(box.highX, places[i].x), std::max(box.highZ, places[i].z)};
        }
        box = {box.lowX - kMargin, box.lowZ - kMargin, box.highX + kMargin, box.highZ + kMargin};
        for (const std::uint32_t t : grid_->inCell(cell)) {
            const auto& [a, b, c] = triangles_[t].corners;
            // Most triangles are to one side of all the places
            if ((a[0] > box.highX && b[0] > box.highX && c[0] > box.highX) ||
                (a[0] < box.lowX && b[0] < box.lowX && c[0] < box.lowX) ||
                (a[2] > box.highZ && b[2] > box.highZ && c[2] > box.highZ) ||
                (a[2] < box.lowZ && b[2] < box.lowZ && c[2] < box.lowZ))
                continue;
            Crossing crossing(triangles_[t].corners);
            if (!crossing.hasArea())
                continue;
            for (std::size_t j = 0; j < size; j++)
                if (crossing.at(places[group[j]]) && !(crossing.height > from))
                    offer(candidates[group[j]], t, crossing.u, crossing.v, crossing.height);
        }
        for (std::size_t j = 0; j < size; j++)
            if (resolve(candidates[group[j]], hits[group[j]], group[j] < full, true))
                found |= 1u << group[j];
    }
    return found;
}

void MeshGround::asV4() {
    const auto narrow = [](double& x) { x = static_cast<double>(static_cast<float>(x)); };
    if (!exact_)
        for (Layer& layer : layers_) {
            narrow(layer.grip);
            for (double* x : {&layer.traits.grip, &layer.traits.wetGrip, &layer.traits.drag,
                              &layer.traits.bumpHeight, &layer.traits.bumpLength, &layer.traits.bumpRise,
                              &layer.traits.rumble, &layer.traits.highest, &layer.textureLength})
                narrow(*x);
        }
    exact_ = true;
}

double MeshGround::bump(const Candidate& candidate) const {
    const Layer& layer = layerOf(candidate.triangle);
    if (!(layer.textureLength > 0.0))
        return 0.0;
    const auto& [a, b, c] = skins_[candidate.triangle].texture;
    const double first = 1.0 - candidate.u - candidate.v;
    const double along = first * a[0] + candidate.u * b[0] + candidate.v * c[0];
    const double across = first * a[1] + candidate.u * b[1] + candidate.v * c[1];
    const double fadeAt = std::numbers::pi * js::min(1.0, js::max(0.0, across));
    return bumpAt(layer.traits, along * layer.textureLength, exact_ ? exact::sin(fadeAt) : js::sin(fadeAt),
                  exact_);
}

bool MeshGround::resolve(const Candidates& candidates, GroundHit& hit, bool full, bool kerbs) const {
    const auto& [coarse, kerb, any, drivable, overriding, fallback, named, namedCount] = candidates;

    // What the car drives on, without kerbs
    Candidate base;
    if (overriding.found && std::max(drivable.height, coarse.height) <= overriding.height + kOverrideReach)
        base = overriding;
    else if (drivable.found && (!coarse.found || drivable.height >= coarse.height - kCoarseReach))
        base = drivable;
    else if (coarse.found)
        base = coarse;
    if (fallback.found && (!base.found || fallback.height > base.height + kFallbackReach))
        base = fallback;

    Candidate contact = base;
    // Whose normal it is
    Candidate facing = base;
    if (base.found) {
        if (kerbs && kerb.found && kerb.height >= base.height - (fitted_ ? kSame : 0.0) &&
            kerb.height <= base.height + kTallestKerb) {
            const double highest = layerOf(kerb.triangle).traits.highest;
            contact = kerb;
            contact.height = js::min(js::max(base.height, kerb.height), base.height + highest);
            // On one that is too tall the tyre rides in the air, level with the ground
            if (!(kerb.height > base.height + highest + 0.01))
                facing = kerb;
        }
    } else if (!kerbs) {
        return false;
    } else {
        contact = facing = kerb.found ? kerb : any;
        if (!contact.found)
            return false;
    }
    const double height = contact.height + bump(contact);
    if (!full) {
        hit.height = height;
        return true;
    }

    // The highest surface near that height names it, a kerb before the others where they were fitted
    std::uint32_t naming = contact.triangle;
    if (const Layer& layer = layerOf(contact.triangle); !layer.raised && !layer.overrides) {
        double best = -kInfinity;
        bool bestRaised = false;
        for (std::size_t i = 0; i < namedCount; i++) {
            if (!(std::abs(named[i].height - contact.height) <= kSame))
                continue;
            const bool raised = fitted_ && layerOf(named[i].triangle).raised;
            if ((raised && !bestRaised) || (raised == bestRaised && named[i].height > best)) {
                best = named[i].height;
                naming = named[i].triangle;
                bestRaised = raised;
            }
        }
    }

    const auto& [a, b, c] = skins_[facing.triangle].normals;
    const double first = 1.0 - facing.u - facing.v;
    const auto part = [&](std::size_t i) { return first * a[i] + facing.u * b[i] + facing.v * c[i]; };
    const Vector3 normal{part(0), part(1), part(2)};
    const double size = js::hypot(normal.x, normal.y, normal.z);

    const Layer& layer = layerOf(naming);
    hit = {.height = height,
           .normal = normal * (1.0 / (size > 0.0 ? size : 1.0)),
           .surface = layer.surface,
           .grip = layer.grip,
           .traits = layer.traits,
           .layer = triangles_[naming].layer,
           .pitMargin = layerOf(naming).pitMargin};
    return true;
}

} // namespace lcd
