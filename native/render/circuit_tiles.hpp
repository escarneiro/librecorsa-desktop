#pragma once

#include "content/model.hpp"
#include "content/scenery.hpp"

#include <cstddef>
#include <vector>

namespace lcd {

/// A circuit's own meshes in tiles with levels, as its scenery's forests have them (the same `tile`, `level`,
/// `from` and `until` node extras): rails, posts, fences and the road itself of a long lap, whole near the
/// eye, plainer further out and not at all past `until`. As the web's `attachCircuitTiles`: their levels
/// change all at once (never copy by copy), and their shadows are those of the level drawn.
struct CircuitTiles {
    /// Judged by the box round their first level's meshes
    std::vector<Scenery::Tile> tiles;
    /// For each tile and each of its levels, the circuit's nodes whose meshes it draws
    std::vector<std::vector<std::vector<std::size_t>>> nodes;

    bool empty() const { return tiles.empty(); }
};

CircuitTiles circuitTiles(const Model& circuit);

/// The circuit's nodes that a frame doesn't draw, after `picker` chose from the tiles: the levels not shown
/// @param out added to
void hiddenByTiles(const CircuitTiles& tiles, const SceneryPicker& picker, std::vector<std::size_t>& out);

} // namespace lcd
