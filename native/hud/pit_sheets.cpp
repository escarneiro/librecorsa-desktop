#include "hud/pit_sheets.hpp"

#include "core/jsmath.hpp"
#include "core/js_text.hpp"

#include <cmath>

namespace lcd::hud {

namespace {

constexpr const char* kDot = " \u00b7 ";
/// Less damage than this isn't repaired
constexpr double kLeastDamage = 0.03;
/// What a clean change of tyres takes (s)
constexpr double kUsualChange = 2.6;
constexpr double kFeetPerMetre = 3.280839895;

std::string whole(double value) {
    return js::text(js::round(value));
}

std::string stopsText(int stops) {
    return stops == 0 ? "No stops" : js::text(stops) + (stops == 1 ? " stop" : " stops");
}

} // namespace

const char* compoundName(CompoundSlot compound) {
    static constexpr std::array<const char*, kCompoundSlots> kNames{"Soft", "Medium", "Hard", "Intermediate", "Wet"};
    return kNames[static_cast<std::size_t>(compound)];
}

PitSheet pitSheet(const PitReading& pit, const PitPlans& plans) {
    PitSheet out;
    const auto plan = matchingPlan(plans, pit.orders);
    out.plan = plan ? std::string("Plan ") + static_cast<char>('A' + *plan) : "Custom";
    const bool damaged = pit.damage >= kLeastDamage;
    const double repair = damaged ? repairSeconds(pit.damage, 0) : 0.0;
    out.repairs = pit.orders.repair && damaged;
    out.repair = !pit.orders.repair ? "Off" : damaged ? "On +" + js::toFixed(repair, 1) + " s" : "On";
    out.stops = pit.required > 0 ? js::text(pit.stops) + " of " + js::text(pit.required) + " stops"
                                 : stopsText(pit.stops);
    out.owes = pit.required > pit.stops;
    out.twoCompounds = pit.twoCompounds;
    out.damage = damaged ? whole(pit.damage * 100.0) + "% damage" + kDot + "repair adds " +
                               js::toFixed(repair, 1) + " s"
                         : "No damage to repair";
    out.foot = std::string(compoundName(pit.orders.compound)) + (out.repairs ? " + repair" : "") + kDot +
               "Stop \u2248" + js::toFixed(js::max(kUsualChange, pit.orders.repair ? repair : 0.0), 1) + " s";
    return out;
}

std::string pitSummary(const PitReading& pit) {
    return pit.orders.boxing ? "Boxing" : stopsText(pit.stops);
}

std::optional<PitPill> pitPill(const PitReading& pit, double kmh, SpeedUnit unit, const std::string& limiterKey,
                               bool lastLaps) {
    using Tone = PitPill::Tone;
    PitPill out;
    const std::string box = "Box " + js::text(static_cast<double>(pit.box) + 1.0);
    const auto limiter = [&] {
        out.tone = pit.overLimit ? Tone::Bad : Tone::Info;
        out.badge = "Limiter " + js::text(pit.limitKmh);
    };
    switch (pit.phase) {
    case PitPhase::Servicing:
        out.tone = out.ring = Tone::Bad;
        out.badge = "Crew";
        out.compound = pit.orders.compound;
        out.line = std::string("Fitting ") + compoundName(pit.orders.compound) +
                   (pit.repair > 0.0 && pit.orders.repair ? std::string(kDot) + "repairing" : "");
        out.side = js::toFixed(pit.left, 1) + " s";
        out.work = pit.total > 0.0 ? js::max(0.0, js::min(1.0, 1.0 - pit.left / pit.total)) : 1.0;
        return out;
    case PitPhase::Released:
        out.tone = out.ring = Tone::Good;
        out.badge = "Go";
        out.done = true;
        out.line = "Stop " + js::toFixed(pit.total, 1) + " s";
        return out;
    case PitPhase::Box:
        out.tone = out.ring = Tone::Good;
        out.badge = "Stop";
        out.line = box;
        return out;
    case PitPhase::Lane:
        out.ring = pit.overLimit ? Tone::Bad : pit.limiter ? Tone::Info : Tone::Neutral;
        if (pit.limiter)
            limiter();
        else
            out.badge = "Pit lane";
        if (!pit.toBox)
            out.line = pit.limiter ? "Pit lane" : "";
        else if (*pit.toBox > 0.0)
            out.line = box + " in " + whole(*pit.toBox) + " m";
        else
            out.line = box + " passed";
        out.side = whole(std::abs(kmh));
        out.fault = pit.overLimit;
        return out;
    case PitPhase::Approach: {
        out.tone = out.ring = Tone::Warn;
        out.badge = "Box";
        const bool miles = unit == SpeedUnit::Mph;
        if (pit.toEntry) {
            const double ahead = js::round((miles ? *pit.toEntry * kFeetPerMetre : *pit.toEntry) / 10.0) * 10.0;
            out.line = std::string("Pit entry on the ") + (pit.entryOnRight ? "right" : "left");
            if (ahead > 0.0)
                out.line += kDot + js::text(ahead) + (miles ? " ft" : " m");
            out.side = "Limit " + whole(miles ? pit.limitKmh / kKmhPerMph : pit.limitKmh) + " " + speedUnit(unit);
        } else {
            out.line = std::string("Pit entry") + kDot + "limit " + js::text(pit.limitKmh) + " km/h";
        }
        if (!limiterKey.empty())
            out.key = "Limiter: " + limiterKey;
        return out;
    }
    case PitPhase::Track:
        break;
    }
    if (pit.limiter) {
        limiter();
        out.ring = Tone::Info;
        return out;
    }
    if (pit.required <= pit.stops)
        return std::nullopt;
    out.badge = "Pit " + js::text(pit.stops) + "/" + js::text(pit.required);
    if (lastLaps) {
        const int left = pit.required - pit.stops;
        out.tone = out.ring = Tone::Warn;
        out.urgent = true;
        out.line = std::string("Box") + kDot + js::text(left) + (left == 1 ? " stop" : " stops") + " required";
    }
    return out;
}

std::optional<RecoveryWords> recoveryWords(const RecoveryReading& recovery) {
    RecoveryWords out;
    if (recovery.left) {
        out.title = "Tow";
        out.detail = std::string(recovery.toPits ? "In the pits, crew at work" : "Marshals recovering the car") +
                     kDot + js::text(std::ceil(*recovery.left)) + " s";
        out.towed = true;
        return out;
    }
    if (!recovery.found)
        return std::nullopt;
    if (recovery.found->offered)
        out.tow = std::string("Tow to pit") + kDot + whole(recovery.takes) + " s";
    switch (recovery.found->why) {
    case Immobile::Stalled:
        out.title = "Engine stalled";
        out.stalled = true;
        out.alarm = recovery.found->offered;
        break;
    case Immobile::Stuck:
        out.title = "Car stuck";
        out.detail = "The car is not moving";
        out.alarm = true;
        break;
    case Immobile::NoFuel:
        out.title = "Out of fuel";
        out.detail = "The tank is empty";
        out.alarm = true;
        break;
    case Immobile::OffRoad:
        out.title = "Off the road";
        out.detail = "Stopped off the road";
        break;
    }
    return out;
}

} // namespace lcd::hud
