#pragma once

#include "hud/hud_format.hpp"
#include "sim/lap_analysis.hpp"

#include <array>
#include <optional>
#include <string>
#include <vector>

/// What the lap telemetry page shows (the web's `LapTelemetryView`). Its colours are the design system's
/// names
/// ("volt", "gain" ...), which the player's palette gives their meaning.
namespace lcd::hud {

struct TelemetryPoint {
    double x = 0.0;
    double y = 0.0;
};

/// One value over the lap, the lines of both laps
struct TelemetryChannel {
    /// The box that the lines are in, on a drawing of `kWidth` by `kHeight`
    static constexpr double kWidth = 720.0;
    static constexpr double kHeight = 84.0;
    static constexpr double kLeft = 42.0;
    static constexpr double kRight = 712.0;
    static constexpr double kTop = 8.0;
    static constexpr double kBottom = 74.0;

    struct Tick {
        double y = 0.0;
        std::string label{};
    };
    std::string title{};
    std::string unit{};
    std::vector<Tick> ticks{};
    /// Of the line at 0, if it has one
    std::optional<double> zero{};
    /// The reference's, dashed, and the compared one's
    std::array<std::vector<TelemetryPoint>, 2> lines{};
    std::array<std::string, 2> inks{};
};

/// Both lines round the circuit, seen from above
struct TelemetryMap {
    static constexpr double kWidth = 200.0;
    double height = 0.0;
    std::array<std::vector<TelemetryPoint>, 2> lines{};
    /// Of the compared one's pieces, one less than its points: where it gains and loses
    std::vector<std::string> inks{};
};

struct TelemetryPage {
    struct Sector {
        std::string name{};
        std::string time{};
        std::string delta{};
        std::string ink{};
    };
    struct Remark {
        std::string title{};
        std::string detail{};
    };

    /// "+0.214 s", and whether the compared lap is no slower
    std::string delta{};
    bool good = false;
    /// Each lap's time
    std::array<std::string, 2> times{};
    std::vector<TelemetryChannel> channels{};
    /// Where the sectors end, across the channels
    std::array<double, 2> splits{};
    /// Under them: the start, the ends of the sectors and the lap's
    std::array<std::string, 4> foot{};
    TelemetryMap map{};
    std::array<Sector, 3> sectors{};
    std::vector<Remark> remarks{};
};
/// @param laps with points
TelemetryPage telemetryPage(const LapAnalysis& laps, SpeedUnit unit);

/// What the page says of one place of the lap
struct TelemetryCursor {
    /// Across the channels
    double x = 0.0;
    /// "At 812 m" and "+0.214 s"
    std::string place{};
    std::string delta{};
    /// Each channel's values, the reference's first
    std::vector<std::array<std::string, 2>> values{};
};
/// @param point one of `laps.points`
TelemetryCursor telemetryCursor(const LapAnalysis& laps, std::size_t point, SpeedUnit unit);

/// "Personal best", "Latest lap" or "Lap 4", with "· Invalid" when it doesn't count
std::string lapChoiceName(const LapChoice& lap);

} // namespace lcd::hud
