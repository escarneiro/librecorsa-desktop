#include "hud/lap_card.hpp"

#include "core/js_text.hpp"
#include "core/jsmath.hpp"

#include <algorithm>
#include <cmath>

namespace lcd::hud {

namespace {

double inUnit(double kmh, SpeedUnit unit) {
    return unit == SpeedUnit::Mph ? kmh / kKmhPerMph : kmh;
}

std::string wholeSpeed(double kmh, SpeedUnit unit) {
    return js::text(js::round(inUnit(kmh, unit)));
}

LapCard::Status statusOf(const LapSummary& lap, bool brief) {
    if (!lap.valid)
        return {.words = brief             ? "Invalid"
                         : lap.touchedWall ? "Invalid: touched a barrier"
                                           : "Invalid: track limits",
                .tone = Tone::Loss,
                .trend = std::nullopt};
    if (lap.autopilot && !brief)
        return {.words = "Autopilot: not ranked", .tone = Tone::Caution, .trend = std::nullopt};
    if (lap.best)
        return {.words = brief ? "PB" : "Personal best", .tone = Tone::Best, .trend = std::nullopt};
    if (!lap.toBest)
        return {};
    const double seconds = *lap.toBest / 1000.0;
    const int trend = seconds == 0.0 ? 0 : seconds < 0.0 ? 1 : -1;
    return {.words = formatDelta(seconds),
            .tone = trend == 0  ? Tone::Chalk
                    : trend > 0 ? Tone::Gain
                                : Tone::Loss,
            .trend = trend};
}

/// Without the "Turn 3 - " that its number says already (`cornerName`), with a hyphen or a long dash
std::string shortName(const std::string& name) {
    static constexpr std::string_view kTurn = "Turn ";
    static constexpr std::string_view kDigits = "0123456789";
    static constexpr std::string_view kDash = "\u2014";
    if (!name.starts_with(kTurn))
        return name;
    std::size_t at = name.find_first_not_of(kDigits, kTurn.size());
    if (at == std::string::npos || at == kTurn.size())
        return name;
    at = name.find_first_not_of(' ', at);
    if (at == std::string::npos)
        return name;
    if (name[at] == '-')
        at++;
    else if (std::string_view(name).substr(at).starts_with(kDash))
        at += kDash.size();
    else
        return name;
    at = name.find_first_not_of(' ', at);
    return at == std::string::npos ? std::string() : name.substr(at);
}

LapCard::Corner cornerOf(const LapSummary::Corner& corner, double fastest, SpeedUnit unit) {
    LapCard::Corner out{.number = corner.number,
                        .name = shortName(corner.name),
                        .speed = wholeSpeed(corner.speed, unit) + " " + speedUnit(unit),
                        .change = "-",
                        .tone = Tone::Slate,
                        .height = 17.0 + (corner.speed / fastest) * 83.0};
    if (!corner.best)
        return out;
    const double change = inUnit(corner.speed, unit) - inUnit(*corner.best, unit);
    if (std::abs(change) < 0.05) {
        out.change = "0.0";
        return out;
    }
    out.change = (change > 0.0 ? "+" : "\u2212") + js::toFixed(std::abs(change), 1);
    out.tone = change > 0.0 ? Tone::Gain : Tone::Caution;
    return out;
}

} // namespace

LapCard lapCard(const LapSummary& lap, int number, SpeedUnit unit, bool hillClimb) {
    LapCard out;
    out.title = (hillClimb ? "Run " : "Lap ") + std::to_string(number);
    out.time = formatLapTime(lap.time);
    out.line = statusOf(lap, true);
    out.card = statusOf(lap, false);
    for (std::size_t i = 0; i < out.sectors.size(); i++) {
        // On your own the session's best is yours (`lapMark`)
        const double time = lap.sectors[i];
        const bool slower = lap.bestSectors[i] && time > *lap.bestSectors[i] + 0.5;
        out.sectors[i] = {.time = js::toFixed(time / 1000.0, 3),
                          .words = "Sector " + std::to_string(i + 1) + (slower ? ": slower" : ": best"),
                          .tone = slower ? Tone::Caution : Tone::Best};
    }
    const std::string per = speedUnit(unit);
    out.figures = {{{wholeSpeed(lap.topSpeed, unit), "Top " + per},
                    {wholeSpeed(lap.meanSpeed, unit), "Avg " + per},
                    {js::toFixed(lap.fullThrottle, 0) + "%", "Full throttle"},
                    {js::toFixed(lap.braking, 0) + "%", "Braking"}}};
    out.theoretical = lap.theoretical ? formatLapTime(lap.theoretical) : "-";

    double fastest = 1.0;
    for (const LapSummary::Corner& corner : lap.corners)
        fastest = js::max(fastest, corner.speed);
    double most = -1.0;
    for (std::size_t i = 0; i < lap.corners.size(); i++) {
        const LapSummary::Corner& corner = lap.corners[i];
        out.corners.push_back(cornerOf(corner, fastest, unit));
        if (corner.best && std::abs(corner.speed - *corner.best) > most) {
            most = std::abs(corner.speed - *corner.best);
            out.picked = i;
        }
    }
    return out;
}

} // namespace lcd::hud
