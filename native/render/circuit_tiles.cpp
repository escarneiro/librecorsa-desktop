#include "render/circuit_tiles.hpp"

#include "content/three_tree.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <map>
#include <optional>
#include <string>

namespace lcd {

namespace {

using Json = nlohmann::json;

struct Told {
    std::string tile;
    double level = 0.0;
    double from = 0.0;
    std::optional<double> until;
};

/// The web takes a node only with all three of the right kind
std::optional<Told> toldBy(const Node& node) {
    if (node.extras.empty())
        return std::nullopt;
    const Json extras = extrasObject(node.extras);
    const auto tile = extras.find("tile");
    const auto level = extras.find("level");
    const auto from = extras.find("from");
    if (tile == extras.end() || !tile->is_string() || level == extras.end() || !level->is_number() ||
        from == extras.end() || !from->is_number())
        return std::nullopt;
    Told out{tile->get<std::string>(), level->get<double>(), from->get<double>(), std::nullopt};
    if (const auto until = extras.find("until"); until != extras.end() && until->is_number())
        out.until = until->get<double>();
    return out;
}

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
    /// Its corners where `to` puts them, as Box3.applyMatrix4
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

Box boxOf(const Mesh& mesh) {
    Box out;
    for (const MeshPart& part : mesh.parts)
        for (const Vertex& v : part.vertices)
            out.add({v.position[0], v.position[1], v.position[2]});
    return out;
}

} // namespace

CircuitTiles circuitTiles(const Model& circuit) {
    CircuitTiles out;
    std::vector<std::optional<Told>> told;
    told.reserve(circuit.nodes.size());
    for (const Node& node : circuit.nodes)
        told.push_back(toldBy(node));
    if (std::ranges::none_of(told, [](const auto& t) { return t.has_value(); }))
        return out;
    // Each node goes with the nearest one above it (or itself) that says so; what is hidden for good stays so
    std::vector<std::optional<std::size_t>> owner(circuit.nodes.size());
    for (std::size_t n = 0; n < circuit.nodes.size(); n++)
        for (std::optional<std::size_t> at = n; at; at = circuit.nodes[*at].parent) {
            if (circuit.nodes[*at].hidden)
                break;
            if (told[*at]) {
                owner[n] = *at;
                break;
            }
        }
    const std::vector<Matrix> world = circuit.worldMatrices();
    std::map<std::size_t, Box> meshBoxes;
    // By tile's name, then by level
    struct Draft {
        std::map<double, std::vector<std::size_t>> levels;
        std::map<double, Told> said;
    };
    std::map<std::string, Draft> drafts;
    std::vector<std::string> order;
    for (std::size_t n = 0; n < circuit.nodes.size(); n++) {
        if (!owner[n] || !circuit.nodes[n].mesh)
            continue;
        const Told& t = *told[*owner[n]];
        auto [draft, isNew] = drafts.try_emplace(t.tile);
        if (isNew)
            order.push_back(t.tile);
        draft->second.levels[t.level].push_back(n);
        draft->second.said.try_emplace(t.level, t);
    }
    for (const std::string& name : order) {
        const Draft& draft = drafts.at(name);
        // Judged by the first level's meshes, wherever they and their copies stand
        Box box;
        for (const std::size_t n : draft.levels.begin()->second) {
            const Node& node = circuit.nodes[n];
            const Box& local =
                meshBoxes.try_emplace(*node.mesh, boxOf(circuit.meshes[*node.mesh])).first->second;
            if (node.copies)
                for (const Matrix& place : circuit.copies[*node.copies].places)
                    box.add(local, multiply(world[n], place));
            else
                box.add(local, world[n]);
        }
        if (box.empty())
            continue;
        Scenery::Tile tile{};
        double corner = 0.0;
        for (std::size_t i = 0; i < 3; i++) {
            tile.low[i] = static_cast<float>(box.low[i]);
            tile.high[i] = static_cast<float>(box.high[i]);
            tile.centre[i] = static_cast<float>((box.low[i] + box.high[i]) / 2.0);
            corner = std::hypot(corner, (box.high[i] - box.low[i]) / 2.0);
        }
        tile.reach = static_cast<float>(corner);
        std::vector<std::vector<std::size_t>>& nodes = out.nodes.emplace_back();
        for (const auto& [number, level] : draft.levels) {
            Scenery::Level& made = tile.levels.emplace_back();
            made.from = std::max(0.0, draft.said.at(number).from);
            nodes.push_back(level);
        }
        // Nothing past the last level's end
        tile.end = draft.said.rbegin()->second.until.value_or(Scenery::kForever);
        out.tiles.push_back(std::move(tile));
    }
    return out;
}

void hiddenByTiles(const CircuitTiles& tiles, const SceneryPicker& picker, std::vector<std::size_t>& out) {
    std::vector<std::size_t> shown(tiles.tiles.size(), std::numeric_limits<std::size_t>::max());
    for (const SceneryPicker::Shown& s : picker.shown())
        if (s.tile < shown.size())
            shown[s.tile] = s.level;
    for (std::size_t t = 0; t < tiles.nodes.size(); t++)
        for (std::size_t level = 0; level < tiles.nodes[t].size(); level++)
            if (level != shown[t])
                out.insert(out.end(), tiles.nodes[t][level].begin(), tiles.nodes[t][level].end());
}

} // namespace lcd
