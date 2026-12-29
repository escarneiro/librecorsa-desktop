#include "hud/lap_telemetry.hpp"

#include "core/js_text.hpp"
#include "core/jsmath.hpp"
#include "hud/mfd_sheets.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace lcd::hud {

namespace {

constexpr double kFeetPerMetre = 3.280839895;
constexpr double kAcross = TelemetryChannel::kRight - TelemetryChannel::kLeft;
constexpr double kUp = TelemetryChannel::kBottom - TelemetryChannel::kTop;

double speedIn(double kmh, SpeedUnit unit) {
    return unit == SpeedUnit::Mph ? kmh / kKmhPerMph : kmh;
}

double metresIn(double metres, SpeedUnit unit) {
    return unit == SpeedUnit::Mph ? metres * kFeetPerMetre : metres;
}

const char* metresUnit(SpeedUnit unit) {
    return unit == SpeedUnit::Mph ? "ft" : "m";
}

std::string distance(double metres, SpeedUnit unit) {
    return js::text(js::round(metresIn(metres, unit))) + " " + metresUnit(unit);
}

/// What a channel shows
struct Shown {
    const char* title;
    const char* unit;
    std::array<const char*, 2> inks;
    double low;
    double high;
    std::vector<double> ticks;
    bool zero;
    int digits;
    std::array<double, 2> (*values)(const LapAnalysis::Point&, SpeedUnit);
};

std::array<double, 2> percent(const std::array<double, 2>& share) {
    return {share[0] * 100.0, share[1] * 100.0};
}

std::array<double, 2> speeds(const LapAnalysis::Point& p, SpeedUnit unit) {
    return {speedIn(p.speed[0], unit), speedIn(p.speed[1], unit)};
}

/// From the top of the page down
std::vector<Shown> shownOf(const LapAnalysis& laps, SpeedUnit unit) {
    double fastest = -std::numeric_limits<double>::infinity();
    double most = 0.5;
    for (const LapAnalysis::Point& p : laps.points) {
        const std::array<double, 2> speed = speeds(p, unit);
        fastest = std::max({fastest, speed[0], speed[1]});
        most = std::max(most, std::abs(p.delta));
    }
    const double top = std::max(80.0, std::ceil(fastest / 50.0) * 50.0);
    using Point = LapAnalysis::Point;
    return {
        {"Brake",
         "%",
         {"caution", "brake"},
         0.0,
         100.0,
         {0.0, 50.0, 100.0},
         false,
         0,
         [](const Point& p, SpeedUnit) { return percent(p.brake); }},
        {"Speed",
         speedUnit(unit),
         {"volt", "info"},
         0.0,
         top,
         {0.0, js::round(top / 2.0), top},
         false,
         0,
         speeds},
        {"Throttle",
         "%",
         {"volt", "throttle"},
         0.0,
         100.0,
         {0.0, 50.0, 100.0},
         false,
         0,
         [](const Point& p, SpeedUnit) { return percent(p.throttle); }},
        {"Gear",
         "#",
         {"caution", "info"},
         1.0,
         8.0,
         {2.0, 4.0, 6.0, 8.0},
         false,
         0,
         [](const Point& p, SpeedUnit) { return p.gear; }},
        {"Steering",
         "%",
         {"best", "pink"},
         -100.0,
         100.0,
         {-100.0, 0.0, 100.0},
         true,
         0,
         [](const Point& p, SpeedUnit) { return percent(p.steer); }},
        {"Time delta",
         "s",
         {"slate", "gain"},
         -most,
         most,
         {js::fixed(-most, 1), 0.0, js::fixed(most, 1)},
         true,
         3,
         [](const Point& p, SpeedUnit) { return std::array{0.0, p.delta}; }},
    };
}

TelemetryChannel channelOf(const Shown& kind, const LapAnalysis& laps, SpeedUnit unit) {
    const double span = kind.high - kind.low;
    const auto heightOf = [&](double value) {
        return TelemetryChannel::kTop + (1.0 - (value - kind.low) / span) * kUp;
    };
    TelemetryChannel out{.title = kind.title, .unit = kind.unit, .inks = {kind.inks[0], kind.inks[1]}};
    for (const double tick : kind.ticks)
        out.ticks.push_back({heightOf(tick), js::text(tick)});
    if (kind.zero)
        out.zero = heightOf(0.0);
    for (const LapAnalysis::Point& p : laps.points) {
        const std::array<double, 2> values = kind.values(p, unit);
        for (std::size_t lap = 0; lap < 2; lap++)
            out.lines[lap].push_back({TelemetryChannel::kLeft + p.progress * kAcross,
                                      std::max(TelemetryChannel::kTop,
                                               std::min(TelemetryChannel::kBottom, heightOf(values[lap])))});
    }
    return out;
}

TelemetryMap mapOf(const LapAnalysis& laps) {
    constexpr double kInfinite = std::numeric_limits<double>::infinity();
    constexpr double kPad = 12.0;
    constexpr double kInner = TelemetryMap::kWidth - kPad * 2.0;
    std::array<double, 2> low{kInfinite, kInfinite};
    std::array<double, 2> high{-kInfinite, -kInfinite};
    for (const LapAnalysis::Point& p : laps.points)
        for (std::size_t lap = 0; lap < 2; lap++) {
            low = {std::min(low[0], p.x[lap]), std::min(low[1], p.z[lap])};
            high = {std::max(high[0], p.x[lap]), std::max(high[1], p.z[lap])};
        }
    const double wide = std::max(1.0, high[0] - low[0]);
    const double deep = std::max(1.0, high[1] - low[1]);
    const double inner = std::max(76.0, std::min(180.0, js::round(deep / wide * kInner)));
    const double scale = std::min(kInner / wide, inner / deep);
    const double left = kPad + (kInner - wide * scale) / 2.0;
    const double top = kPad + (inner - deep * scale) / 2.0;

    TelemetryMap out{.height = inner + kPad * 2.0};
    std::vector<double> gains;
    double most = 0.0;
    for (std::size_t i = 0; i < laps.points.size(); i++) {
        const LapAnalysis::Point& p = laps.points[i];
        for (std::size_t lap = 0; lap < 2; lap++)
            out.lines[lap].push_back({left + (p.x[lap] - low[0]) * scale, top + (p.z[lap] - low[1]) * scale});
        if (i == 0)
            continue;
        gains.push_back(p.delta - laps.points[i - 1].delta);
        most = std::min(most, gains.back());
    }
    // What it gains in a piece (s): some, and nearly the most anywhere
    for (const double by : gains)
        out.inks.push_back(by < -0.002  ? (by <= most * 0.65 && most < -0.008 ? "best" : "gain")
                           : by > 0.002 ? "loss"
                                        : "slate");
    return out;
}

TelemetryPage::Remark wordsOf(const LapAnalysis::Remark& remark, SpeedUnit unit) {
    using Kind = LapAnalysis::Remark::Kind;
    const std::string number = js::text(remark.number);
    const double by = std::abs(remark.by);
    if (remark.kind == Kind::Sector) {
        const bool lost = remark.tone == LapAnalysis::Remark::Tone::Loss;
        return {"Sector " + number + (lost ? " time loss" : " time gain"),
                (lost ? "Lost " : "Gained ") + js::toFixed(by, 2) + " s in Sector " + number + "."};
    }
    const std::string turn = "Turn " + number;
    const std::string named = remark.turn.empty() ? turn : turn + " (" + remark.turn + ")";
    if (remark.kind == Kind::Apex)
        return {named + " apex speed", "Carried " + js::text(std::max(1.0, js::round(speedIn(by, unit)))) +
                                           " " + speedUnit(unit) + (remark.by > 0.0 ? " higher" : " lower") +
                                           " minimum speed through " + turn + "."};
    return {named + " braking point", "Braked ~" + js::text(std::max(1.0, js::round(metresIn(by, unit)))) +
                                          " " + metresUnit(unit) + (remark.by < 0.0 ? " earlier" : " later") +
                                          " into " + turn + "."};
}

} // namespace

TelemetryPage telemetryPage(const LapAnalysis& laps, SpeedUnit unit) {
    TelemetryPage out;
    out.delta = formatDelta(laps.delta / 1000.0) + " s";
    out.good = laps.delta <= 0.0;
    out.times = {formatLapTime(laps.time[0]), formatLapTime(laps.time[1])};
    for (const Shown& kind : shownOf(laps, unit))
        out.channels.push_back(channelOf(kind, laps, unit));
    for (std::size_t i = 0; i < 2; i++)
        out.splits[i] = TelemetryChannel::kLeft + laps.shares[i] * kAcross;
    out.foot = {distance(0.0, unit), "S1 (" + distance(laps.splits[0], unit) + ")",
                "S2 (" + distance(laps.splits[1], unit) + ")", distance(laps.length, unit)};
    out.map = mapOf(laps);
    for (std::size_t i = 0; i < 3; i++) {
        const LapAnalysis::Sector& sector = laps.sectors[i];
        const bool both = sector.time[0] > 0.0 && sector.time[1] > 0.0;
        out.sectors[i] = {.name = "S" + std::to_string(i + 1),
                          .time = formatSectorTime(sector.time[1]) + " s",
                          .delta = both ? formatDelta(sector.delta / 1000.0) + " s" : "–",
                          .ink = !both                 ? "slate"
                                 : sector.delta <= 0.0 ? "gain"
                                                       : "caution"};
    }
    for (const LapAnalysis::Remark& remark : laps.remarks)
        out.remarks.push_back(wordsOf(remark, unit));
    return out;
}

TelemetryCursor telemetryCursor(const LapAnalysis& laps, std::size_t point, SpeedUnit unit) {
    const LapAnalysis::Point& p = laps.points[point];
    TelemetryCursor out{.x = TelemetryChannel::kLeft + p.progress * kAcross,
                        .place = "At " + distance(p.s, unit),
                        .delta = formatDelta(p.delta) + " s"};
    for (const Shown& kind : shownOf(laps, unit)) {
        const std::array<double, 2> values = kind.values(p, unit);
        const auto written = [&](double value) {
            return kind.digits > 0 ? formatDelta(value, kind.digits) : js::toFixed(value, 0);
        };
        out.values.push_back({written(values[0]), written(values[1])});
    }
    return out;
}

std::string lapChoiceName(const LapChoice& lap) {
    const std::string name = lap.kind == LapChoice::Kind::Best ? "Personal best"
                             : lap.kind == LapChoice::Kind::Latest
                                 ? "Latest lap"
                                 : "Lap " + std::to_string(lap.number.value_or(1));
    return lap.valid ? name : name + " · Invalid";
}

} // namespace lcd::hud
