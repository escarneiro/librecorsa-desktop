#include "content/car_wipers.hpp"

#include "content/extfx_values.hpp"
#include "content/three_tree.hpp"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <numbers>
#include <optional>
#include <string>

namespace lcd {

namespace {

constexpr double kPerDegree = std::numbers::pi / 180.0;
/// As the converter names it
constexpr const char* kClip = "ext_wiper";
/// A blade's way is looked at this often in a stroke out and back
constexpr std::size_t kSamples = 64;

/// A wiper's part lies this close to the windscreen, and no farther beside it (m)
constexpr double kOffGlass = 0.15;
constexpr double kBeside = 0.2;
/// Shorter parts are joints and screws (m)
constexpr double kShortest = 0.2;
/// Less than this is no stroke
constexpr double kLeastSweepDeg = 20.0;
/// Parts of one wiper lie no farther apart (m)
constexpr double kTogether = 0.05;
/// Where a wiper that is all one part, arm and blade, begins to wipe, as a share of its length
constexpr double kBareArm = 0.25;
/// A wiper parked upright goes at most this far to either side
constexpr double kMostAsideDeg = 70.0;
/// And stays this far within the glass (m)
constexpr double kWithin = 0.03;

using Flat = std::array<double, 2>;

double along(const Flat& a, const Flat& b) {
    return a[0] * b[0] + a[1] * b[1];
}
/// How far b is turned from a, to the left
double turning(const Flat& a, const Flat& b) {
    return a[0] * b[1] - a[1] * b[0];
}
Flat less(const Flat& a, const Flat& b) {
    return {a[0] - b[0], a[1] - b[1]};
}
double far(const Flat& a, const Flat& b) {
    return std::hypot(a[0] - b[0], a[1] - b[1]);
}
Flat flat(const Vector3& onGlass) {
    return {onGlass.x, onGlass.y};
}

/// From the nodes' own places to the model
std::vector<Matrix> worldsOf(const Model& model, const std::vector<Matrix>& local) {
    std::vector<Matrix> out(local.size());
    std::vector<bool> known(local.size(), false);
    const auto world = [&](const auto& self, std::size_t node) -> const Matrix& {
        if (!known[node]) {
            const auto parent = model.nodes[node].parent;
            out[node] = parent ? multiply(self(self, *parent), local[node]) : local[node];
            known[node] = true;
        }
        return out[node];
    };
    for (std::size_t n = 0; n < local.size(); n++)
        world(world, n);
    return out;
}

std::vector<Matrix> localsOf(const Model& model) {
    std::vector<Matrix> out;
    for (const Node& node : model.nodes)
        out.push_back(node.local);
    return out;
}

/// A long part, from end to end
struct Rod {
    std::size_t node = 0;
    /// In the node's own space
    std::array<Vector3, 2> ends;

    std::array<Vector3, 2> at(const Matrix& world, const Windscreen& glass) const {
        return {glass.onGlass(transformed(ends[0], world)), glass.onGlass(transformed(ends[1], world))};
    }
};

/// A part of a wiper that lies on the windscreen, or none
std::optional<Rod> rodOf(const Model& model, std::size_t node, const Matrix& world, const Windscreen& glass) {
    if (!model.nodes[node].mesh)
        return std::nullopt;
    std::vector<Vector3> own;
    std::vector<Vector3> placed;
    for (const MeshPart& part : model.meshes[*model.nodes[node].mesh].parts)
        for (const Vertex& v : part.vertices) {
            own.push_back({v.position[0], v.position[1], v.position[2]});
            placed.push_back(glass.onGlass(transformed(own.back(), world)));
        }
    if (own.empty())
        return std::nullopt;
    // The farthest from any point is an end, and the farthest from that is the other
    const auto farthest = [&](const Vector3& from) {
        const auto found =
            std::ranges::max_element(placed, {}, [&](const Vector3& p) { return lengthSquared(p - from); });
        return static_cast<std::size_t>(found - placed.begin());
    };
    const std::size_t a = farthest(placed[0]);
    const std::size_t b = farthest(placed[a]);
    const Vector3 middle = (placed[a] + placed[b]) * 0.5;
    if (length(placed[a] - placed[b]) < kShortest || std::abs(middle.z) > kOffGlass || middle.x < -kBeside ||
        middle.x > glass.width() + kBeside || middle.y < -kBeside || middle.y > glass.height() + kBeside)
        return std::nullopt;
    return Rod{node, {own[a], own[b]}};
}

/// Which of a wiper's parts has the blade: it reaches farthest, and of an arm and its blade that end
/// together the blade begins later
const Rod& bladeOf(const std::vector<Rod>& rods, const Flat& pivot, const std::vector<Matrix>& worlds,
                   const Windscreen& glass) {
    const auto reach = [&](const Rod& rod) {
        const auto ends = rod.at(worlds[rod.node], glass);
        const double a = far(flat(ends[0]), pivot);
        const double b = far(flat(ends[1]), pivot);
        return std::array{std::min(a, b), std::max(a, b)};
    };
    const Rod* best = &rods.front();
    for (const Rod& rod : rods) {
        constexpr double kSame = 0.03;
        const auto [near, outer] = reach(rod);
        const auto [bestNear, bestOuter] = reach(*best);
        if (outer > bestOuter + kSame || (outer > bestOuter - kSame && near > bestNear))
            best = &rod;
    }
    return *best;
}

/// A blade from one end to the other as it turns about a pivot, not yet its sweep
WiperBlade bladeFrom(const Flat& pivot, Flat a, Flat b, const Windscreen& glass) {
    if (far(a, pivot) > far(b, pivot))
        std::swap(a, b);
    WiperBlade out;
    out.pivot = {pivot[0] / glass.width(), pivot[1] / glass.height()};
    out.inner = far(a, pivot) / glass.height();
    out.outer = far(b, pivot) / glass.height();
    if (out.inner < 0.6 * kBareArm * out.outer) {
        out.inner = kBareArm * out.outer;
        a = pivot;
    }
    const Flat way = less(b, a);
    out.beside = turning(way, less(a, pivot)) / std::hypot(way[0], way[1]) / glass.height();
    out.parkDeg = std::atan2(way[1], way[0]) / kPerDegree;
    if (out.parkDeg < -90.0)
        out.parkDeg += 360.0;
    return out;
}

/// The windscreen's height over its plane
class GlassHeight {
public:
    GlassHeight(const Model& model, const Windscreen& glass) {
        const std::vector<Matrix> worlds = worldsOf(model, localsOf(model));
        for (const PartPlace& place : glass.parts) {
            const MeshPart& part = model.meshes[*model.nodes[place.node].mesh].parts[place.part];
            for (const std::uint32_t i : part.indices) {
                const auto& p = part.vertices[i].position;
                corners_.push_back(glass.onGlass(transformed({p[0], p[1], p[2]}, worlds[place.node])));
            }
        }
    }

    /// Beside the glass, that of its nearest corner
    double at(const Flat& place) const {
        std::optional<double> over;
        const Vector3* nearest = nullptr;
        double nearestIs = 0.0;
        for (std::size_t i = 0; i + 2 < corners_.size(); i += 3) {
            const Vector3& a = corners_[i];
            const Flat ab = less(flat(corners_[i + 1]), flat(a));
            const Flat ac = less(flat(corners_[i + 2]), flat(a));
            const Flat ap = less(place, flat(a));
            const double whole = turning(ab, ac);
            const double u = turning(ap, ac) / whole;
            const double v = turning(ab, ap) / whole;
            if (u >= 0.0 && v >= 0.0 && u + v <= 1.0) {
                const double height = a.z + (corners_[i + 1].z - a.z) * u + (corners_[i + 2].z - a.z) * v;
                over = std::max(over.value_or(height), height);
            }
        }
        if (over)
            return *over;
        for (const Vector3& corner : corners_)
            if (const double is = far(flat(corner), place);
                std::abs(corner.z) < kOffGlass && (nearest == nullptr || is < nearestIs)) {
                nearest = &corner;
                nearestIs = is;
            }
        return nearest == nullptr ? 0.0 : nearest->z;
    }

private:
    std::vector<Vector3> corners_;
};

} // namespace

CarWipers::CarWipers(const Model& model, const Windscreen& glass) {
    findAnimated(model, glass);
    if (blades_.empty())
        findStill(model, glass);
}

void CarWipers::findAnimated(const Model& model, const Windscreen& glass) {
    Clip clip = clipOf(model, kClip, std::vector<bool>(model.nodes.size(), true));
    if (clip.tracks.empty())
        return;
    std::vector<bool> moves(model.nodes.size(), false);
    for (const Clip::Track& track : clip.tracks)
        moves[track.node] = true;

    // Every node's place over the stroke
    std::vector<std::vector<Matrix>> strokes;
    for (std::size_t k = 0; k <= kSamples; k++) {
        std::vector<Matrix> local = localsOf(model);
        const double at = static_cast<double>(k) / static_cast<double>(kSamples) * clip.duration;
        for (const Clip::Track& track : clip.tracks) {
            Placement p = takenApart(local[track.node]);
            sample(track.channels, at, p);
            local[track.node] = placement(p.position, p.turn, p.scale);
        }
        strokes.push_back(worldsOf(model, local));
    }
    // By what the whole wiper hangs from
    struct Wiper {
        std::size_t top;
        std::vector<Rod> rods;
    };
    std::vector<Wiper> wipers;
    for (std::size_t n = 0; n < model.nodes.size(); n++) {
        std::optional<std::size_t> top;
        for (std::optional<std::size_t> at = n; at; at = model.nodes[*at].parent)
            if (moves[*at])
                top = at;
        const auto rod = top ? rodOf(model, n, strokes[0][n], glass) : std::nullopt;
        if (!rod)
            continue;
        auto wiper = std::ranges::find(wipers, *top, &Wiper::top);
        if (wiper == wipers.end())
            wiper = wipers.insert(wiper, {*top, {}});
        wiper->rods.push_back(*rod);
    }
    std::vector<std::size_t> tops;
    for (const Wiper& wiper : wipers) {
        const Flat hub = flat(glass.onGlass(column(strokes[0][wiper.top], 3)));
        const Rod& rod = bladeOf(wiper.rods, hub, strokes[0], glass);
        const auto endsAt = [&](std::size_t k) {
            const auto ends = rod.at(strokes[k][rod.node], glass);
            return std::array{flat(ends[0]), flat(ends[1])};
        };
        const auto parked = endsAt(0);
        const Flat way = less(parked[1], parked[0]);
        std::vector<double> turned;
        for (std::size_t k = 0; k <= kSamples; k++) {
            const auto ends = endsAt(k);
            const Flat now = less(ends[1], ends[0]);
            turned.push_back(std::atan2(turning(way, now), along(way, now)));
        }
        const auto end = std::ranges::max_element(turned, {}, [](double x) { return std::abs(x); });
        const double sweep = *end;
        if (std::abs(sweep) < kLeastSweepDeg * kPerDegree)
            continue;
        // The one place that a turn from the start to the end of the stroke leaves where it is. An arm with a
        // linkage has no such pivot of its own, but is nowhere far from this one.
        const auto ended = endsAt(static_cast<std::size_t>(end - turned.begin()));
        const Flat from{(parked[0][0] + parked[1][0]) / 2.0, (parked[0][1] + parked[1][1]) / 2.0};
        const Flat to{(ended[0][0] + ended[1][0]) / 2.0, (ended[0][1] + ended[1][1]) / 2.0};
        const double aside = 0.5 / std::tan(sweep / 2.0);
        const Flat step = less(to, from);
        const Flat pivot{(from[0] + to[0]) / 2.0 - step[1] * aside,
                         (from[1] + to[1]) / 2.0 + step[0] * aside};
        WiperBlade blade = bladeFrom(pivot, parked[0], parked[1], glass);
        blade.sweepDeg = sweep / kPerDegree;
        for (const double angle : turned)
            blade.swing.push_back(angle / sweep);
        blades_.push_back(std::move(blade));
        tops.push_back(wiper.top);
    }
    // Of the clip, only the wipers: some name half the car
    for (Clip::Track& track : clip.tracks) {
        bool ofWiper = false;
        for (std::optional<std::size_t> at = track.node; at; at = model.nodes[*at].parent)
            ofWiper = ofWiper || std::ranges::count(tops, *at) > 0;
        if (!ofWiper)
            continue;
        rest_.push_back(takenApart(model.nodes[track.node].local));
        clip_.tracks.push_back(std::move(track));
    }
    clip_.duration = clip.duration;
}

void CarWipers::findStill(const Model& model, const Windscreen& glass) {
    const nlohmann::json effects = effectsIn(carNotes(model, threeTree(model, "")));
    std::vector<std::string> names;
    if (effects.contains("windscreen"))
        names = textsIn(effects["windscreen"], "wiperNodes");
    for (const nlohmann::json& entry : entriesIn(effects, "animations"))
        if (textIn(entry, "kind") == "wiper" && entry.contains("procedural"))
            names.push_back(textIn(entry["procedural"], "node"));
    const std::vector<Matrix> worlds = worldsOf(model, localsOf(model));
    std::vector<Rod> rods;
    for (std::size_t n = 0; n < model.nodes.size(); n++) {
        bool named = false;
        for (std::optional<std::size_t> at = n; at; at = model.nodes[*at].parent)
            named = named || std::ranges::count(names, model.nodes[*at].name) > 0;
        if (const auto rod = named ? rodOf(model, n, worlds[n], glass) : std::nullopt)
            rods.push_back(*rod);
    }
    const auto endsOf = [&](const Rod& rod) {
        const auto ends = rod.at(worlds[rod.node], glass);
        return std::array{flat(ends[0]), flat(ends[1])};
    };
    const auto longness = [&](const Rod& rod) { return far(endsOf(rod)[0], endsOf(rod)[1]); };
    // Each arm, with what lies along it
    std::ranges::stable_sort(rods, std::ranges::greater{}, longness);
    std::vector<std::vector<Rod>> wipers;
    for (const Rod& rod : rods) {
        const auto ends = endsOf(rod);
        const Flat middle{(ends[0][0] + ends[1][0]) / 2.0, (ends[0][1] + ends[1][1]) / 2.0};
        const auto lies = std::ranges::find_if(wipers, [&](const std::vector<Rod>& wiper) {
            const auto arm = endsOf(wiper.front());
            const Flat way = less(arm[1], arm[0]);
            const double t = std::clamp(along(less(middle, arm[0]), way) / along(way, way), 0.0, 1.0);
            return far(middle, {arm[0][0] + way[0] * t, arm[0][1] + way[1] * t}) < kTogether;
        });
        if (lies != wipers.end())
            lies->push_back(rod);
        else
            wipers.push_back({rod});
    }
    const GlassHeight height(model, glass);
    for (const std::vector<Rod>& wiper : wipers) {
        // It turns about the arm's lower end
        const auto arm = wiper.front().at(worlds[wiper.front().node], glass);
        const Vector3& foot = arm[0].y < arm[1].y ? arm[0] : arm[1];
        const auto ends = endsOf(bladeOf(wiper, flat(foot), worlds, glass));
        WiperBlade blade = bladeFrom(flat(foot), ends[0], ends[1], glass);
        const double outer = blade.outer * glass.height();
        if (std::abs(blade.parkDeg - 90.0) < 45.0) {
            // Upright, as racing cars park it: to one side, over to the other, and back
            const double room = std::min(foot.x, glass.width() - foot.x) - kWithin;
            blade.sweepDeg =
                std::min(kMostAsideDeg, std::asin(std::clamp(room / outer, 0.0, 1.0)) / kPerDegree);
            for (std::size_t k = 0; k <= kSamples; k++)
                blade.swing.push_back(std::sin(2.0 * std::numbers::pi * static_cast<double>(k) /
                                               static_cast<double>(kSamples)));
        } else {
            // Flat: up, and a single one down on the other side
            blade.sweepDeg = (wipers.size() == 1 ? 180.0 - 2.0 * blade.parkDeg : 90.0 - blade.parkDeg);
        }
        if (std::abs(blade.sweepDeg) < kLeastSweepDeg)
            continue;
        Turned turned{blades_.size(),
                      glass.origin + glass.across * (foot.x + glass.left) +
                          glass.up * (foot.y + glass.bottom) + glass.out * foot.z,
                      glass.across,
                      glass.up,
                      {},
                      {}};
        const auto tipHeight = [&](double degrees) {
            return height.at({foot.x + outer * std::cos(degrees * kPerDegree),
                              foot.y + outer * std::sin(degrees * kPerDegree)});
        };
        const double parkedHeight = tipHeight(blade.parkDeg);
        const double begins = blade.swing.empty() ? 0.0 : -1.0;
        constexpr std::size_t kHeights = 16;
        for (std::size_t k = 0; k <= kHeights; k++) {
            const double share =
                std::lerp(begins, 1.0, static_cast<double>(k) / static_cast<double>(kHeights));
            turned.raised.push_back(
                std::atan((tipHeight(blade.parkDeg + blade.sweepDeg * share) - parkedHeight) / outer));
        }
        for (const Rod& rod : wiper) {
            const auto parent = model.nodes[rod.node].parent;
            turned.parts.push_back(
                {rod.node, worlds[rod.node], parent ? inverted(worlds[*parent]) : placement({}, {})});
        }
        blades_.push_back(std::move(blade));
        turned_.push_back(std::move(turned));
    }
}

std::vector<CarDriver::Posed> CarWipers::pose(double phase) const {
    std::vector<CarDriver::Posed> out;
    for (std::size_t i = 0; i < clip_.tracks.size(); i++) {
        Placement at = rest_[i];
        sample(clip_.tracks[i].channels, std::clamp(phase, 0.0, 1.0) * clip_.duration, at);
        out.push_back({clip_.tracks[i].node, placement(at.position, at.turn, at.scale)});
    }
    if (phase <= 0.0)
        return out;
    for (const Turned& wiper : turned_) {
        const WiperBlade& blade = blades_[wiper.blade];
        const double degrees = blade.degreesAt(phase);
        const double share = (degrees - blade.parkDeg) / blade.sweepDeg;
        const double at = (blade.swing.empty() ? share : (share + 1.0) / 2.0) *
                          static_cast<double>(wiper.raised.size() - 1);
        const auto before = std::min(static_cast<std::size_t>(std::max(0.0, at)), wiper.raised.size() - 2);
        const double raised =
            std::lerp(wiper.raised[before], wiper.raised[before + 1], at - static_cast<double>(before));
        const Vector3 normal = cross(wiper.across, wiper.up);
        const Vector3 way =
            wiper.across * std::cos(degrees * kPerDegree) + wiper.up * std::sin(degrees * kPerDegree);
        const Quaternion turn = aroundAxis(cross(way, normal), raised) *
                                aroundAxis(normal, (degrees - blade.parkDeg) * kPerDegree);
        const Matrix moved = placement(wiper.pivot - rotated(wiper.pivot, turn), turn);
        for (const Turned::Part& part : wiper.parts)
            out.push_back({part.node, multiply(part.fromWorld, multiply(moved, part.world))});
    }
    return out;
}

} // namespace lcd
