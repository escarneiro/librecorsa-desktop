#include "content/scenery.hpp"

#include "content/three_tree.hpp"
#include "core/matrix.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <limits>
#include <map>
#include <set>
#include <stdexcept>
#include <tuple>
#include <utility>

namespace lcd {

namespace {

using Json = nlohmann::json;

/// More than this isn't a forest but a damaged file
constexpr std::size_t kMostCopies = 4'000'000;
/// A level that was shown gives way this much nearer (LOD_HYSTERESIS)
constexpr double kStays = 0.08;
/// How far the sun's shadows reach, and how much further a tile that blends already throws them (m;
/// SHADOW_REACH_MARGIN)
constexpr double kCastReach = 250.0 * 1.4;
/// A placement in a city keeps its level until this much past the change (HYSTERESIS)
constexpr double kPlacedStays = 0.06;
/// Levels from there on are only in the scene, not in the mirrors nor in what the car reflects
/// (VIEW_ONLY_FAR_M); a city's end nearer, and what is smaller isn't there at all (AROUND_M,
/// AROUND_MIN_RADIUS_M; m)
constexpr double kSceneOnly = 360.0;
constexpr double kPlacedAside = 170.0;
constexpr float kSmallestAside = 2.2F;
/// A level that no distance reaches
constexpr double kNever = Scenery::kForever;

struct Box {
    std::array<double, 3> low{1e300, 1e300, 1e300};
    std::array<double, 3> high{-1e300, -1e300, -1e300};

    bool empty() const { return low[0] > high[0]; }
    void add(const std::array<double, 3>& p) {
        for (std::size_t i = 0; i < 3; i++) {
            low[i] = std::min(low[i], p[i]);
            high[i] = std::max(high[i], p[i]);
        }
    }
    /// @param to where `from` is put
    void add(const Box& from, const Matrix& to) {
        for (std::size_t corner = 0; corner < 8 && !from.empty(); corner++) {
            std::array<double, 3> p{};
            for (std::size_t i = 0; i < 3; i++)
                p[i] = ((corner >> i) & 1U) != 0 ? from.high[i] : from.low[i];
            std::array<double, 3> out{};
            for (std::size_t row = 0; row < 3; row++)
                out[row] = to[row] * p[0] + to[4 + row] * p[1] + to[8 + row] * p[2] + to[12 + row];
            add(out);
        }
    }
};

/// As Three.js's Sphere
struct Ball {
    std::array<double, 3> centre{};
    /// Below 0: empty
    double radius = -1.0;

    void add(const Ball& other) {
        if (other.radius < 0.0)
            return;
        if (radius < 0.0) {
            *this = other;
            return;
        }
        const double apart = std::hypot(other.centre[0] - centre[0], other.centre[1] - centre[1],
                                        other.centre[2] - centre[2]);
        if (apart + other.radius <= radius)
            return;
        if (apart + radius <= other.radius) {
            *this = other;
            return;
        }
        const double whole = (apart + radius + other.radius) / 2.0;
        for (std::size_t i = 0; i < 3; i++)
            centre[i] += (other.centre[i] - centre[i]) * (whole - radius) / apart;
        radius = whole;
    }
    Ball movedBy(const Matrix& to) const {
        Ball out;
        double most = 0.0;
        for (std::size_t column = 0; column < 3; column++)
            most = std::max(most, std::hypot(to[4 * column], to[4 * column + 1], to[4 * column + 2]));
        for (std::size_t row = 0; row < 3; row++)
            out.centre[row] = to[row] * centre[0] + to[4 + row] * centre[1] + to[8 + row] * centre[2] + to[12 + row];
        out.radius = radius * most;
        return out;
    }
};

/// Round the middle of its box, as `computeBoundingSphere`
Ball ballOf(const Mesh& mesh, const Box& box) {
    Ball out;
    if (box.empty())
        return out;
    for (std::size_t i = 0; i < 3; i++)
        out.centre[i] = (box.low[i] + box.high[i]) / 2.0;
    for (const MeshPart& part : mesh.parts)
        for (const Vertex& v : part.vertices)
            out.radius = std::max(out.radius, std::hypot(v.position[0] - out.centre[0], v.position[1] - out.centre[1],
                                                         v.position[2] - out.centre[2]));
    return out;
}

/// What a node says of itself; the web takes only values of the right kind
struct Said {
    std::optional<std::string> tile;
    double level = 0.0;
    double from = 0.0;
    std::optional<double> until;
    bool shadow = true;
    std::optional<double> shadowFrom;
    bool fade = false;
};

std::optional<double> numberIn(const Json& extras, const char* key) {
    const auto found = extras.find(key);
    return found != extras.end() && found->is_number() ? std::optional(found->get<double>()) : std::nullopt;
}

bool saysOf(const Json& extras, const char* key, bool wanted) {
    const auto found = extras.find(key);
    return found != extras.end() && found->is_boolean() && found->get<bool>() == wanted;
}

Said said(const Json& extras) {
    Said out;
    if (const auto tile = extras.find("tile");
        tile != extras.end() && tile->is_string() && numberIn(extras, "level"))
        out.tile = tile->get<std::string>();
    out.level = numberIn(extras, "level").value_or(0.0);
    out.from = std::max(0.0, numberIn(extras, "from").value_or(0.0));
    out.until = numberIn(extras, "until");
    out.shadow = !saysOf(extras, "shadow", false);
    out.shadowFrom = numberIn(extras, "shadowFrom");
    out.fade = saysOf(extras, "fade", true);
    return out;
}

/// Leaf cards (`leafShading`, `registerCutout`), seen from both sides like all that stands here many times
void makeLeaves(Material& m) {
    m.doubleSided = true;
    if (m.alphaMode != AlphaMode::Mask)
        return;
    m.coverage = true;
    if (!m.baseColorTexture)
        return;
    m.leaf = true;
    const Json extras = extrasObject(m.extras);
    m.leafAlpha = numberIn(extras, "alphaPerMip").value_or(m.leafAlpha);
    m.leafEdges = saysOf(extras, "edgeFade", true);
}

/// A city's cut-outs that are leaves, by their materials' names (`attachCityScenery`)
bool namesLeaves(const std::string& name) {
    std::string lower = name;
    std::ranges::transform(lower, lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    constexpr std::array kLeaves{"leaf", "bush", "tree", "poppy", "dandelion", "_imp"};
    return std::ranges::any_of(kLeaves, [&](const char* part) { return lower.find(part) != std::string::npos; });
}

double distanceTo(const Scenery::Tile& tile, const std::array<float, 3>& eye) {
    const double x = double{tile.centre[0]} - eye[0];
    const double y = double{tile.centre[1]} - eye[1];
    const double z = double{tile.centre[2]} - eye[2];
    return std::max(0.0, std::sqrt(x * x + y * y + z * z) - tile.reach);
}

/// @param last the level it had
/// @return its levels' number for none
std::size_t placedLevel(const Scenery::Tile& tile, double distance, std::size_t last, double reach) {
    const std::vector<Scenery::Level>& levels = tile.levels;
    if (last < levels.size() && distance >= levels[last].from * reach * (1.0 - kPlacedStays) &&
        distance < levels[last].until * reach * (1.0 + kPlacedStays))
        return last;
    for (std::size_t i = levels.size(); i-- > 0;)
        if (distance >= levels[i].from * reach)
            return distance < levels[i].until * reach ? i : levels.size();
    return levels.size();
}

class Maker {
public:
    explicit Maker(Model model) : from_(std::move(model)), world_(from_.worldMatrices()) {
        for (const Mesh& mesh : from_.meshes) {
            Box& box = boxes_.emplace_back();
            for (const MeshPart& part : mesh.parts)
                for (const Vertex& v : part.vertices)
                    box.add({v.position[0], v.position[1], v.position[2]});
        }
        for (const Node& node : from_.nodes)
            extras_.push_back(extrasObject(node.extras));
    }

    Scenery make() {
        std::set<std::size_t> many;
        const bool city = std::ranges::any_of(extras_, [](const Json& e) { return jsTruthy(e, "city"); });
        for (std::size_t n = 0; n < from_.nodes.size(); n++) {
            if (const auto names = extras_[n].find("replaces");
                names != extras_[n].end() && names->is_array()) {
                out_.replaces.clear();
                for (const Json& name : *names)
                    if (name.is_string())
                        out_.replaces.push_back(name.get<std::string>());
            }
            if (!from_.nodes[n].mesh || !isShown(n))
                continue;
            if (city && addToCity(n))
                continue;
            addNode(n);
            if (from_.nodes[n].copies)
                many.insert(*from_.nodes[n].mesh);
        }
        for (const Draft& draft : drafts_)
            finish(draft);
        for (auto& [name, set] : sets_)
            place(set);
        if (out_.tiles.empty())
            throw std::runtime_error("Can't read the scenery: there is nothing in it");
        std::set<std::size_t> made;
        for (const std::size_t mesh : many)
            for (const MeshPart& part : from_.meshes[mesh].parts)
                if (part.material && made.insert(*part.material).second)
                    makeLeaves(from_.materials[*part.material]);
        for (const std::size_t mesh : placedMeshes_)
            for (const MeshPart& part : from_.meshes[mesh].parts)
                if (part.material && made.insert(*part.material).second) {
                    Material& m = from_.materials[*part.material];
                    if (m.alphaMode != AlphaMode::Mask)
                        continue;
                    m.coverage = true;
                    if (namesLeaves(m.name))
                        makeLeaves(m);
                }
        // Each mesh once: where its copies are is told apart
        from_.nodes.clear();
        from_.roots.clear();
        from_.scenes.clear();
        from_.shownScene.reset();
        from_.copies.clear();
        for (std::size_t m = 0; m < from_.meshes.size(); m++) {
            Node node;
            node.local = placement({}, {});
            node.mesh = m;
            node.casts.assign(from_.meshes[m].parts.size(), true);
            from_.nodes.push_back(std::move(node));
            from_.roots.push_back(m);
        }
        out_.model = std::move(from_);
        return std::move(out_);
    }

private:
    struct DraftLevel {
        Said said;
        std::vector<Scenery::Group> groups;
        Box box;
    };
    struct Draft {
        std::map<double, DraftLevel> levels;
    };

    /// One level of one of a city's models, all its placements
    struct PlacedLevel {
        double number = 0.0;
        Said said;
        std::vector<Scenery::Group> groups;
        /// The nodes they come from
        std::vector<std::size_t> nodes;
    };

    /// Whether the shown scene has it
    bool isShown(std::size_t n) const {
        while (from_.nodes[n].parent)
            n = *from_.nodes[n].parent;
        return std::ranges::find(from_.roots, n) != from_.roots.end();
    }

    /// @return false for what belongs to no model and throws no shadow: always there, as in a forest
    bool addToCity(std::size_t n) {
        for (std::optional<std::size_t> at = n; at; at = from_.nodes[*at].parent) {
            const Json& extras = extras_[*at];
            if (jsTruthy(extras, "cityShadow")) {
                addShadow(n);
                return true;
            }
            const auto set = extras.find("citySet");
            const std::optional<double> number = numberIn(extras, "level");
            if (set == extras.end() || !set->is_string() || !number)
                continue;
            // Only what stands there many times is a placement
            if (!from_.nodes[n].copies)
                return true;
            std::vector<PlacedLevel>& levels = sets_[set->get<std::string>()];
            auto level = std::ranges::find(levels, *number, &PlacedLevel::number);
            if (level == levels.end())
                level = levels.insert(levels.end(), PlacedLevel{*number, said(extras), {}, {}});
            Box unused;
            level->groups.push_back(groupOf(n, unused));
            level->nodes.push_back(n);
            placedMeshes_.insert(*from_.nodes[n].mesh);
            return true;
        }
        return false;
    }

    /// Seen by the sun alone
    void addShadow(std::size_t n) {
        Box box;
        const Scenery::Group group = groupOf(n, box);
        if (group.count == 0 || box.empty())
            return;
        Scenery::Tile tile{};
        tile.levels.resize(2);
        tile.levels[0].castsAs = 1;
        tile.levels[1].from = kNever;
        tile.levels[1].groups.push_back(group);
        bound(tile, box);
        for (std::size_t i = 0; i < 3; i++) {
            tile.low[i] = static_cast<float>(box.low[i]);
            tile.high[i] = static_cast<float>(box.high[i]);
        }
        out_.tiles.push_back(std::move(tile));
    }

    void place(std::vector<PlacedLevel>& levels) {
        std::ranges::stable_sort(levels, {}, &PlacedLevel::number);
        const std::uint32_t count = levels.front().groups.front().count;
        std::vector<Ball> balls;
        for (const std::size_t n : levels.front().nodes)
            balls.push_back(ballOf(from_.meshes[*from_.nodes[n].mesh], boxes_[*from_.nodes[n].mesh]));
        for (const PlacedLevel& level : levels)
            for (const Scenery::Group& group : level.groups)
                if (group.count != count)
                    throw std::runtime_error("Can't read the scenery: a model's levels don't stand in the same places");
        for (std::uint32_t copy = 0; copy < count; copy++) {
            Scenery::Tile tile{};
            tile.placed = true;
            Ball ball;
            for (std::size_t i = 0; i < balls.size(); i++) {
                const std::size_t n = levels.front().nodes[i];
                if (balls[i].radius >= 0.0)
                    ball.add(balls[i].movedBy(multiply(world_[n], from_.copies[*from_.nodes[n].copies].places[copy])));
            }
            if (ball.radius < 0.0)
                continue;
            tile.reach = static_cast<float>(ball.radius);
            for (std::size_t i = 0; i < 3; i++)
                tile.centre[i] = static_cast<float>(ball.centre[i]);
            for (std::size_t i = 0; i < levels.size(); i++) {
                Scenery::Level& made = tile.levels.emplace_back();
                made.from = levels[i].said.from;
                made.until = i + 1 < levels.size() ? levels[i + 1].said.from
                                                   : levels[i].said.until.value_or(Scenery::kForever);
                for (const Scenery::Group& group : levels[i].groups)
                    made.groups.push_back({group.mesh, group.first + copy, 1});
            }
            tile.end = tile.levels.back().until;
            out_.tiles.push_back(std::move(tile));
        }
    }

    static void bound(Scenery::Tile& tile, const Box& box) {
        double corner = 0.0;
        for (std::size_t i = 0; i < 3; i++) {
            tile.centre[i] = static_cast<float>((box.low[i] + box.high[i]) / 2.0);
            corner = std::hypot(corner, (box.high[i] - box.low[i]) / 2.0);
        }
        tile.reach = static_cast<float>(corner);
    }

    void addNode(std::size_t n) {
        // The tile may be said by a node above
        Said told;
        for (std::optional<std::size_t> at = n; at && !told.tile; at = from_.nodes[*at].parent)
            told = said(extras_[*at]);
        std::size_t index = drafts_.size();
        if (told.tile)
            index = byName_.try_emplace(*told.tile, index).first->second;
        else
            told = Said{};
        if (index == drafts_.size())
            drafts_.emplace_back();
        DraftLevel& level =
            drafts_[index].levels.try_emplace(told.level, DraftLevel{told, {}, {}}).first->second;
        const Scenery::Group group = groupOf(n, level.box);
        if (group.count > 0)
            level.groups.push_back(group);
    }

    Scenery::Group groupOf(std::size_t n, Box& around) {
        const Node& node = from_.nodes[n];
        const Copies once{{placement({}, {})}, {}};
        const Copies& copies = node.copies ? from_.copies[*node.copies] : once;
        for (const Matrix& place : copies.places)
            around.add(boxes_[*node.mesh], multiply(world_[n], place));
        // A tile's levels are often the same trees
        const auto key = std::pair(node.copies.value_or(from_.copies.size() + n), world_[n]);
        const auto [known, isNew] = placed_.try_emplace(key, static_cast<std::uint32_t>(out_.copies.size()));
        const auto count = static_cast<std::uint32_t>(copies.places.size());
        if (isNew) {
            if (copies.places.size() > kMostCopies - out_.copies.size())
                throw std::runtime_error("Can't read the scenery: too many copies");
            for (std::size_t i = 0; i < copies.places.size(); i++) {
                const Matrix at = multiply(world_[n], copies.places[i]);
                Scenery::Copy& copy = out_.copies.emplace_back();
                for (std::size_t row = 0; row < 3; row++)
                    for (std::size_t column = 0; column < 4; column++)
                        copy.rows[row][column] = static_cast<float>(at[4 * column + row]);
                copy.colour = {1.0F, 1.0F, 1.0F, 1.0F};
                if (!copies.colours.empty())
                    std::ranges::copy(copies.colours[i], copy.colour.begin());
            }
        }
        return {*node.mesh, known->second, count};
    }

    void finish(const Draft& draft) {
        Scenery::Tile tile{};
        Box all;
        tile.blends =
            std::ranges::all_of(draft.levels, [](const auto& level) { return level.second.said.fade; });
        double end = 0.0;
        for (const auto& [number, level] : draft.levels)
            end = std::max(end, level.said.until.value_or(0.0));
        std::map<double, std::size_t> places;
        for (const auto& [number, level] : draft.levels) {
            places[number] = tile.levels.size();
            Scenery::Level& made = tile.levels.emplace_back();
            made.from = level.said.from;
            made.until = level.said.until.value_or(Scenery::kForever);
            made.casts = level.said.shadow;
            made.groups = level.groups;
            if (made.from > 0.0) {
                made.range[0] = static_cast<float>(made.from - levelSpread(made.from));
                made.range[1] = static_cast<float>(made.from);
            }
            if (level.said.until) {
                // The last goes before it ends, the others while the next is there already
                const double spread = levelSpread(made.until);
                const bool last = made.until == end;
                made.range[2] = static_cast<float>(last ? made.until - spread : made.until);
                made.range[3] = static_cast<float>(last ? made.until : made.until + spread);
            }
            if (!level.box.empty()) {
                all.add(level.box.low);
                all.add(level.box.high);
            }
        }
        const Box& first = draft.levels.begin()->second.box;
        if (first.empty())
            return;
        for (const auto& [number, level] : draft.levels)
            if (const auto as = level.said.shadowFrom ? places.find(*level.said.shadowFrom) : places.end();
                as != places.end())
                tile.levels[places[number]].castsAs = as->second;
        tile.end = tile.levels.back().until;
        for (std::size_t i = 0; i < 3; i++) {
            tile.low[i] = static_cast<float>(first.low[i]);
            tile.high[i] = static_cast<float>(first.high[i]);
        }
        bound(tile, all);
        out_.tiles.push_back(std::move(tile));
    }

    Model from_;
    std::vector<Matrix> world_;
    std::vector<Json> extras_;
    /// As from_.meshes
    std::vector<Box> boxes_;
    std::vector<Draft> drafts_;
    std::map<std::string, std::size_t> byName_;
    std::map<std::string, std::vector<PlacedLevel>> sets_;
    std::set<std::size_t> placedMeshes_;
    std::map<std::pair<std::size_t, Matrix>, std::uint32_t> placed_;
    Scenery out_;
};

} // namespace

bool Scenery::blends() const {
    return std::ranges::any_of(tiles, &Tile::blends);
}

bool Scenery::city() const {
    return std::ranges::any_of(tiles, &Tile::placed);
}

Scenery parseScenery(std::span<const std::byte> glb) {
    return Maker(parseCopiedModel(glb)).make();
}

Scenery loadScenery(const std::filesystem::path& file) {
    return Maker(loadCopiedModel(file)).make();
}

void hideReplaced(Model& circuit, const Scenery& scenery) {
    for (const std::string& name : scenery.replaces) {
        const auto found = std::ranges::find(circuit.nodes, sanitizedName(name),
                                             [](const Node& node) { return sanitizedName(node.name); });
        if (found != circuit.nodes.end())
            found->hidden = true;
    }
}

double levelSpread(double distance) {
    return distance > 0.0 ? std::max(0.16 * distance, std::min(12.0, 0.5 * distance)) : 0.0;
}

std::uint32_t drawnOf(std::uint32_t count, double density) {
    if (count == 0)
        return 0;
    return std::clamp(static_cast<std::uint32_t>(std::floor(count * density + 0.5)), 1U, count);
}

std::optional<std::size_t> levelAside(const Scenery::Tile& tile, std::size_t level, const std::array<float, 3>& eye) {
    if (!tile.placed)
        return tile.levels[level].from < kSceneOnly ? std::optional(level) : std::nullopt;
    if (tile.reach < kSmallestAside || distanceTo(tile, eye) >= kPlacedAside)
        return std::nullopt;
    return std::min(level + 1, tile.levels.size() - 1);
}

void SceneryPicker::pick(std::span<const Scenery::Tile> tiles, const std::array<float, 3>& eye,
                         double reach) {
    levels_.resize(tiles.size(), std::numeric_limits<std::size_t>::max());
    shown_.clear();
    casting_.clear();
    for (std::size_t t = 0; t < tiles.size(); t++) {
        const Scenery::Tile& tile = tiles[t];
        if (tile.placed) {
            const double distance = distanceTo(tile, eye);
            // Most of a city is too far away: known without its levels
            const bool gone = distance >= tile.end * reach * (1.0 + kPlacedStays);
            levels_[t] = gone ? std::numeric_limits<std::size_t>::max()
                              : placedLevel(tile, distance, levels_[t], reach);
            if (!gone && levels_[t] < tile.levels.size())
                shown_.push_back({t, levels_[t]});
            continue;
        }
        const std::vector<Scenery::Level>& levels = tile.levels;
        double near = 0.0;
        double far = 0.0;
        for (std::size_t i = 0; i < 3; i++) {
            const double below = double{tile.low[i]} - eye[i];
            const double above = double{eye[i]} - tile.high[i];
            near = std::hypot(near, std::max({below, above, 0.0}));
            far = std::hypot(far, std::max(std::abs(below), std::abs(above)));
        }
        if (tile.blends) {
            for (std::size_t i = 0; i < levels.size(); i++) {
                const double from = levels[i].from;
                const double next = i + 1 < levels.size() ? levels[i + 1].from : tile.end;
                if (far > (from - levelSpread(from)) * reach && near < (next + levelSpread(next)) * reach)
                    shown_.push_back({t, i});
            }
            if (near > kCastReach)
                continue;
            // Whatever is drawn, so that no shadow changes its shape
            for (std::size_t i = levels.size(); i-- > 0;)
                if (levels[i].casts) {
                    casting_.push_back({t, i});
                    break;
                }
            continue;
        }
        std::size_t level = 0;
        for (; level < levels.size(); level++) {
            double next = (level + 1 < levels.size() ? levels[level + 1].from : tile.end) * reach;
            if (levels_[t] == level + 1)
                next -= next * kStays;
            if (near < next)
                break;
        }
        levels_[t] = level;
        if (level == levels.size())
            continue;
        shown_.push_back({t, level});
        if (levels[level].castsAs)
            casting_.push_back({t, *levels[level].castsAs});
        else if (levels[level].casts)
            casting_.push_back({t, level});
    }
}

} // namespace lcd
