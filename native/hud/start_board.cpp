#include "hud/start_board.hpp"

#include "core/js_text.hpp"
#include "core/jsmath.hpp"

#include <cmath>

namespace lcd::hud {

namespace {

/// Of the clutch's way that counts as held
constexpr double kClutchIn = 0.9;

double in(double kmh, SpeedUnit unit) {
    return unit == SpeedUnit::Mph ? kmh / kKmhPerMph : kmh;
}

} // namespace

RollingBoard rollingBoard(const Formation& formation, double speed, bool limited, SpeedUnit unit) {
    using Stage = Formation::Stage;
    using Zone = FormationGauge::Zone;
    const double now = std::isfinite(speed) ? speed : 0.0;
    RollingBoard out;
    out.limit = static_cast<int>(js::round(in(formation.pace * 3.6, unit)));
    out.unit = speedUnit(unit);
    out.headline = formation.stage == Stage::Rolling ? "Rolling start" : "Get ready for green";
    out.gauge = formationGauge(now, formation.pace);
    const std::string limit = std::to_string(out.limit) + " " + out.unit;
    out.line = out.gauge.zone == Zone::Fast   ? "Slow down: limit " + limit
               : out.gauge.zone == Zone::Slow ? "Speed up to " + limit
                                              : "Hold " + limit;
    out.speed = js::toFixed(js::max(0.0, in(now, unit)), 1);
    if (formation.stage >= Stage::Three)
        out.count = 3 - (static_cast<int>(formation.stage) - static_cast<int>(Stage::Three));
    out.limited = limited;
    return out;
}

LaunchCue launchCue(double clutch, double rpm, const std::array<double, 2>& revs) {
    const double now = js::max(0.0, std::isfinite(rpm) ? rpm : 0.0);
    return {.clutch = clutch,
            .clutchIn = clutch >= kClutchIn,
            .revs = js::min(1.0, now / revs[0]),
            .revsUp = now >= revs[0]};
}

std::string outWords(OutReason why) {
    switch (why) {
    case OutReason::Damage:
        return "Terminal damage";
    case OutReason::Collision:
        return "Collision damage";
    case OutReason::Wall:
        return "Barrier impact";
    case OutReason::Suspension:
        return "Suspension failure";
    case OutReason::TrackLimits:
        return "Track limits";
    case OutReason::TimeLimit:
        return "Time expired";
    case OutReason::Disconnected:
        return "Disconnected";
    case OutReason::RaceControl:
        return "Race control";
    }
    return {};
}

} // namespace lcd::hud
