#pragma once

#include "content/model.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace lcd {

/// What stands beside a circuit many times over, in a file of its own (`mesh.scenery` in its track data):
/// forests. Its trees are in tiles, each with several levels, the plainer ones for further away. As the web's
/// scenery-instances.ts and lod-fade.ts; not its cities nor what only its phones and Ultra have.
struct Scenery {
    static constexpr double kForever = std::numeric_limits<double>::infinity();

    /// One of a mesh's copies, as model.glsl has it: rows from the mesh to the world, and what it is tinted
    /// with
    struct Copy {
        std::array<std::array<float, 4>, 3> rows;
        std::array<float, 4> colour;
    };
    /// Some of them, all of one mesh. Any first part of it is spread evenly over the tile.
    struct Group {
        std::size_t mesh = 0;
        std::uint32_t first = 0;
        std::uint32_t count = 0;

        bool operator==(const Group&) const = default;
    };
    struct Level {
        /// From where on it is drawn, and in a tile that blends, until where (m)
        double from = 0.0;
        double until = kForever;
        bool casts = true;
        /// Its shadow is that level's (in Tile::levels)
        std::optional<std::size_t> castsAs;
        std::vector<Group> groups;
        /// In a tile that blends, a copy comes in from the first to the second and goes from the third to the
        /// fourth (m)
        std::array<float, 4> range{-2.0F, -1.0F, 1e8F, 2e8F};
    };
    struct Tile {
        /// Around the first level's copies: how far away it is
        std::array<float, 3> low;
        std::array<float, 3> high;
        /// Around all that any level draws
        std::array<float, 3> centre;
        float reach = 0.0F;
        /// Its levels change copy by copy, not all at once
        bool blends = false;
        /// Nothing of it is drawn from there on (m)
        double end = kForever;
        /// The nearest first
        std::vector<Level> levels;
    };

    /// The meshes, each at one node of the same number, with their materials and pictures
    Model model;
    std::vector<Copy> copies;
    std::vector<Tile> tiles;
    /// The circuit's own nodes that it stands in for
    std::vector<std::string> replaces;

    bool blends() const;
};

/// @throws std::runtime_error when it can't be read
Scenery parseScenery(std::span<const std::byte> glb);
Scenery loadScenery(const std::filesystem::path& file);

/// Hides those of a circuit's own that its scenery stands in for
void hideReplaced(Model& circuit, const Scenery& scenery);

/// How far a change of level spreads either side of where it is (`lodFadeM`; m)
double levelSpread(double distance);

/// How many of a group are drawn
/// @param density 0 to 1
std::uint32_t drawnOf(std::uint32_t count, double density);

/// Which levels of the tiles a frame shows, from where the scene is seen: the mirrors show the same
class SceneryPicker {
public:
    struct Shown {
        // In Scenery::tiles, and in the tile's levels
        std::size_t tile;
        std::size_t level;

        bool operator==(const Shown&) const = default;
    };

    /// @param reach how much further out than the file says the levels change
    void pick(std::span<const Scenery::Tile> tiles, const std::array<float, 3>& eye, double reach);
    const std::vector<Shown>& shown() const { return shown_; }
    /// What throws shadows
    const std::vector<Shown>& casting() const { return casting_; }

private:
    /// For each tile that doesn't blend, the level it had: its levels' number for none
    std::vector<std::size_t> levels_;
    std::vector<Shown> shown_;
    std::vector<Shown> casting_;
};

} // namespace lcd
