#include "sim/cell_grid.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace lcd {

namespace {

constexpr double kCell = 4.0;
/// 32 x 32 km
constexpr double kMostCells = 67'108'864.0;
constexpr std::size_t kBusy = 64;
/// What a finer cell should have, about
constexpr double kFineItems = 16.0;
constexpr double kFinest = 8.0;

/// Which of `count` cells in a row a number of cells from its start is in, or the nearest
std::size_t clamped(double cells, std::size_t count) {
    return static_cast<std::size_t>(std::clamp(std::floor(cells), 0.0, static_cast<double>(count - 1)));
}

} // namespace

template <typename ForEach> void CellGrid::fill(std::size_t cells, ForEach forEach) {
    std::vector<std::uint32_t> starts(cells + 1);
    forEach([&](std::size_t cell, std::uint32_t) { starts[cell + 1]++; });
    for (std::size_t c = 0; c < cells; c++)
        starts[c + 1] += starts[c];
    std::vector<std::uint32_t> items(starts[cells]);
    std::vector<std::uint32_t> next(starts.begin(), starts.end() - 1);
    forEach([&](std::size_t cell, std::uint32_t item) { items[next[cell]++] = item; });
    starts_ = std::move(starts);
    items_ = std::move(items);
}

CellGrid::CellGrid(std::span<const std::optional<LevelBox>> boxes) {
    constexpr double inf = std::numeric_limits<double>::infinity();
    LevelBox all{inf, inf, -inf, -inf};
    for (const auto& box : boxes) {
        if (!box)
            continue;
        all.lowX = std::min(all.lowX, box->lowX);
        all.lowZ = std::min(all.lowZ, box->lowZ);
        all.highX = std::max(all.highX, box->highX);
        all.highZ = std::max(all.highZ, box->highZ);
    }
    if (all.lowX == inf)
        all = {0.0, 0.0, 1.0, 1.0};
    const double columns = std::max(1.0, std::ceil((all.highX - all.lowX) / kCell));
    const double rows = std::max(1.0, std::ceil((all.highZ - all.lowZ) / kCell));
    if (!(columns * rows <= kMostCells))
        throw std::runtime_error("The circuit's ground or walls are spread too far apart");
    lowX_ = all.lowX;
    lowZ_ = all.lowZ;
    columns_ = static_cast<std::size_t>(columns);
    rows_ = static_cast<std::size_t>(rows);

    fill(columns_ * rows_, [&](auto put) {
        for (std::size_t i = 0; i < boxes.size(); i++) {
            const std::optional<Cells> cells = boxes[i] ? cellsOver(*boxes[i]) : std::nullopt;
            if (!cells)
                continue;
            for (std::size_t row = cells->firstRow; row <= cells->lastRow; row++)
                for (std::size_t column = cells->firstColumn; column <= cells->lastColumn; column++)
                    put(row * columns_ + column, static_cast<std::uint32_t>(i));
        }
    });
}

std::optional<CellGrid::Cells> CellGrid::cellsOver(const LevelBox& box) const {
    if (std::isnan(box.lowX) || std::isnan(box.lowZ) || std::isnan(box.highX) || std::isnan(box.highZ))
        return std::nullopt;
    return Cells{clamped((box.lowX - lowX_) / kCell, columns_),
                 clamped((box.highX - lowX_) / kCell, columns_), clamped((box.lowZ - lowZ_) / kCell, rows_),
                 clamped((box.highZ - lowZ_) / kCell, rows_)};
}

void CellGrid::splitBusyCells(std::span<const std::optional<LevelBox>> boxes) {
    const std::size_t cells = columns_ * rows_;
    std::vector<Split> splits(cells);
    std::size_t count = cells;
    for (std::size_t c = 0; c < cells; c++) {
        const std::size_t things = inCell(c).size();
        if (things <= kBusy)
            continue;
        const double across =
            std::clamp(std::ceil(std::sqrt(static_cast<double>(things) / kFineItems)), 2.0, kFinest);
        splits[c] = {static_cast<std::uint32_t>(count), static_cast<std::uint32_t>(across)};
        count += static_cast<std::size_t>(across * across);
    }
    if (count == cells)
        return;

    fill(count, [&](auto put) {
        for (std::size_t c = 0; c < cells; c++) {
            const auto [first, across] = splits[c];
            if (across == 0) {
                for (const std::uint32_t item : inCell(c))
                    put(c, item);
                continue;
            }
            // In the same steps as `cellAt`, so that a thing is in the cell of each place it covers
            const auto fine = [&](double place, double low, std::size_t cell) {
                return clamped(((place - low) / kCell - static_cast<double>(cell)) * across, across);
            };
            const std::size_t column = c % columns_;
            const std::size_t row = c / columns_;
            for (const std::uint32_t item : inCell(c)) {
                const LevelBox& box = *boxes[item];
                const std::size_t lastRow = fine(box.highZ, lowZ_, row);
                const std::size_t lastColumn = fine(box.highX, lowX_, column);
                for (std::size_t z = fine(box.lowZ, lowZ_, row); z <= lastRow; z++)
                    for (std::size_t x = fine(box.lowX, lowX_, column); x <= lastColumn; x++)
                        put(first + z * across + x, item);
            }
        }
    });
    splits_ = std::move(splits);
}

std::optional<std::size_t> CellGrid::cellAt(double x, double z) const {
    const double acrossX = (x - lowX_) / kCell;
    const double acrossZ = (z - lowZ_) / kCell;
    if (!(acrossX >= 0.0 && acrossZ >= 0.0 && acrossX < static_cast<double>(columns_) &&
          acrossZ < static_cast<double>(rows_)))
        return std::nullopt;
    const double column = std::floor(acrossX);
    const double row = std::floor(acrossZ);
    const std::size_t cell = static_cast<std::size_t>(row) * columns_ + static_cast<std::size_t>(column);
    if (splits_.empty() || splits_[cell].across == 0)
        return cell;
    const auto [first, across] = splits_[cell];
    return first + clamped((acrossZ - row) * across, across) * across +
           clamped((acrossX - column) * across, across);
}

} // namespace lcd
