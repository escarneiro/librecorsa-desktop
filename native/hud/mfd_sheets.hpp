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
    /// The fuel (kg) and the battery's charge (points of %, less than 0 when it gained) that it took, as the
    /// wear
    double fuel = 0.0;
    double charge = 0.0;
};

/// What a lap uses up: the mean of the tyres' wear (%), the fuel (kg) and the battery's charge (%)
struct CarStores {
    double wearPct = 0.0;
    double fuel = 0.0;
    double charge = 0.0;
};

/// The last laps of a run (the web's `useLapHistory`)
class LapHistory {
public:
    /// Each frame
    /// @param runId another one empties it
    /// @returns whether they changed
    bool update(const LapTimes& times, const CarStores& now, std::uint64_t runId);
    const std::vector<LapRecord>& laps() const { return laps_; }

private:
    std::vector<LapRecord> laps_;
    std::optional<int> lap_;
    std::uint64_t runId_ = 0;
    int completed_ = 0;
    /// As the lap began, if it was seen
    std::optional<CarStores> atStart_;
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
/// The battery, and the fuel where a run burns it
struct EnergySheet {
    bool battery = false;
    /// 0 to 100
    double charge = 0.0;
    /// "2.1 MJ" that the lap's rules leave, empty without a limit; and that they leave next to nothing
    std::string toGive;
    bool noneToGive = false;
    std::string toCharge;
    bool noneToCharge = false;
    /// "of 8.5"
    std::string chargeLimit;
    /// How the battery is used now, as the car's dial has it
    std::string mode;
    /// Of it in a lap, "−2.1%"; and that the charge goes down
    std::string perLap;
    bool drains = false;
    std::string outlook;
    /// It won't last to the flag
    bool runsFlat = false;

    bool burns = false;
    std::string fuel;
    std::string fuelLaps;
    std::string fuelPerLap;
    std::string target;

    enum class Tone { Plain, Good, Caution };
    std::string foot;
    Tone footTone = Tone::Plain;
    std::string advice;
};
struct EnergyNow {
    /// None: no battery
    std::optional<double> charge{};
    // J
    std::optional<double> toGive{};
    std::optional<double> toCharge{};
    std::optional<double> lapCharge{};
    std::string mode{};
    /// kg
    double fuel = 0.0;
    /// The run burns it
    bool burns = false;
    /// The race's lap, and how many are still to go; none outside of a race over laps
    int lap = 0;
    std::optional<double> lapsToGo{};
};
EnergySheet energySheet(const EnergyNow& now, const std::vector<LapRecord>& laps);

/// The closed menu's line: "84°–91°C · 97%"
std::string tyresSummary(const std::array<TyreReading, kWheels>& tyres, TemperatureUnit unit);

} // namespace lcd::hud
