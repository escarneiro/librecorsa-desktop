#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace lcd {

/// A rectangle on the level plane
struct LevelBox {
    double lowX = 0.0;
    double lowZ = 0.0;
    double highX = 0.0;
    double highZ = 0.0;
};

/// Finds what is near a place: things are listed, by number and in order, in each 4 m cell that their box
/// touches.
class CellGrid {
public:
    /// Things without a box are left out. Throws std::runtime_error when they are spread over more than
    /// 30 km or so.
    explicit CellGrid(std::span<const std::optional<LevelBox>> boxes);

    /// Cells with more than 64 things get up to 8 x 8 finer ones, so that no place is slow to look up.
    /// `boxes` are those of the constructor, or a little larger. `cellsOver` and `inCell` can't be used after
    /// this.
    void splitBusyCells(std::span<const std::optional<LevelBox>> boxes);

    /// What may be at a place, none off the grid
    std::span<const std::uint32_t> at(double x, double z) const {
        const std::optional<std::size_t> cell = cellAt(x, z);
        return cell ? inCell(*cell) : std::span<const std::uint32_t>();
    }
    /// Which cell that is: places with the same one have the same things
    std::optional<std::size_t> cellAt(double x, double z) const;
    std::span<const std::uint32_t> inCell(std::size_t cell) const {
        return std::span(items_).subspan(starts_[cell], starts_[cell + 1] - starts_[cell]);
    }

    struct Cells {
        std::size_t firstColumn, lastColumn;
        std::size_t firstRow, lastRow;
    };
    /// The cells that a box touches, or the nearest ones to it. None when it has a NaN.
    std::optional<Cells> cellsOver(const LevelBox& box) const;
    std::size_t columns() const { return columns_; }

private:
    /// The finer cells of a busy one: `across` x `across`, from number `first` on
    struct Split {
        std::uint32_t first = 0;
        std::uint32_t across = 0;
    };

    /// Goes through the cells of every thing twice: to count them, then to fill them
    template <typename ForEach> void fill(std::size_t cells, ForEach forEach);

    double lowX_ = 0.0;
    double lowZ_ = 0.0;
    std::size_t columns_ = 1;
    std::size_t rows_ = 1;
    /// Cell c has items_[starts_[c]] up to items_[starts_[c + 1]]; the finer cells come after the others
    std::vector<std::uint32_t> starts_;
    std::vector<std::uint32_t> items_;
    /// For each cell, if any was split; `across` is 0 for those that weren't
    std::vector<Split> splits_;
};

} // namespace lcd
