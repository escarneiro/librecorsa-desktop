#pragma once

#include "hud/tyre_card.hpp"
#include "sim/drive_state.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

/// What the in-car menu's Info tab shows (the web's `mfd-data.ts` and `mfd/InfoSheets.tsx`), in practice: the
/// driver's own laps and the tyres. The order and gaps to other cars come with racing.
namespace lcd::hud {

struct LapRecord {
    /// From 1 in each run
    int lap = 0;
    double timeMs = 0.0;
    /// 0 where it isn't known
    std::array<double, 3> sectorsMs{};
    bool valid = true;
    /// The tread that it took (%), the mean of the four. NaN for one that wasn't seen from its start
    double wearPct = 0.0;
};

/// The last laps of a run (the web's `useLapHistory`)
class LapHistory {
public:
    /// Each frame
    /// @param runId another one empties it
    /// @returns whether they changed
    bool update(const LapTimes& times, double meanWearPct, std::uint64_t runId);
    const std::vector<LapRecord>& laps() const { return laps_; }

private:
    std::vector<LapRecord> laps_;
    std::optional<int> lap_;
    std::uint64_t runId_ = 0;
    int completed_ = 0;
    /// The wear as the lap began, if it was seen
    std::optional<double> wearAtStart_;
};

/// Seconds to 3 places, "--.---" for none (`formatSectorTime`)
std::string formatSectorTime(double ms);
/// "1 lap", "4 laps"
std::string lapsText(std::size_t count);

/// Laps as a list, the newest first
struct LapsSheet {
    struct Row {
        int lap = 0;
        std::string time;
        std::array<std::string, 3> sectors;
        bool valid = true;
        bool best = false;
        std::array<bool, 3> bestSectors{};
    };
    std::vector<Row> rows;
    /// "Best 1:23.456", or empty
    std::string best;
    std::string count;
};
LapsSheet lapsSheet(const std::vector<LapRecord>& laps);

struct TyresSheet {
    /// "Window 85°–105° · wear 1.2%/lap"
    std::string window;
    struct Corner {
        std::string tread;
        std::string brakes;
        /// The worst thing about it
        std::optional<TyreCondition> worst;
    };
    std::array<Corner, kWheels> corners;
    /// The hottest over its window, "Front left +6° hot", or that all are in it
    std::string heat;
    bool tooHot = false;
    std::string treadLeft;
};
/// Beside `tyreCardReadings`, which has the rest of each corner
TyresSheet tyresSheet(const std::array<TyreReading, kWheels>& tyres, const std::array<double, 2>& window,
                      const std::vector<LapRecord>& laps, TemperatureUnit unit);
/// The closed menu's line: "84°–91°C · 97%"
std::string tyresSummary(const std::array<TyreReading, kWheels>& tyres, TemperatureUnit unit);

} // namespace lcd::hud
