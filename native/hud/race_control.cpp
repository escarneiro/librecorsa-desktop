#include "hud/race_control.hpp"

#include "core/js_text.hpp"

#include <algorithm>
#include <cmath>

namespace lcd::hud {

namespace {

std::string whyOf(const RaceCall& call, const std::string& other) {
    switch (call.why) {
    case RaceFault::Collision:
        return "Causing a collision with " + other;
    case RaceFault::HitAhead:
        return "Contact with " + other + " · hit the car ahead";
    case RaceFault::MovedAcross:
        return "Contact with " + other + " · moved into a car alongside";
    case RaceFault::JumpStart:
        return "Jump start";
    case RaceFault::BigJumpStart:
        return "Jump start · well out of grid box";
    case RaceFault::PitSpeeding:
        return "Pit lane speeding (over " + js::toFixed(call.limit, 0) + " km/h)";
    case RaceFault::TrackLimits:
        return "Track limits";
    case RaceFault::Damage:
        return "Damage";
    case RaceFault::None:
        break;
    }
    return {};
}

} // namespace

RaceCallText raceCallText(const RaceCall& call, bool player,
                          const std::function<std::string(std::size_t)>& nameOf) {
    const std::string other = call.other ? nameOf(*call.other) : std::string();
    const auto name = [&] { return nameOf(call.car); };
    switch (call.kind) {
    case RaceCall::Kind::Investigation:
        return {"Contact with " + other, "Under investigation"};
    case RaceCall::Kind::Penalty: {
        if (call.why == RaceFault::TrackLimits)
            return {name() + " disqualified", whyOf(call, other)};
        const std::string seconds = js::toFixed(call.seconds, 0) + " s ";
        return {player ? seconds + "time penalty" : name() + " · " + seconds + "penalty", whyOf(call, other)};
    }
    case RaceCall::Kind::Warning:
        return {player ? "Warning" : name() + " · Warning", whyOf(call, other)};
    case RaceCall::Kind::NoAction:
        return {"Racing incident", "No further action"};
    case RaceCall::Kind::Out:
        return {player ? "You are out of the race" : name() + " is out of the race", whyOf(call, other)};
    }
    return {};
}

const RaceCall* firstCall(std::span<const RaceCall> calls, RaceMessages shows) {
    const auto it = std::ranges::find_if(calls, [shows](const RaceCall& call) {
        return shows == RaceMessages::All || call.kind != RaceCall::Kind::NoAction;
    });
    return it == calls.end() ? nullptr : &*it;
}

namespace {

std::string wordOf(LimitsCall::Kind kind) {
    switch (kind) {
    case LimitsCall::Kind::Warning:
        return "Warning";
    case LimitsCall::Kind::FinalWarning:
        return "Final warning";
    case LimitsCall::Kind::Penalty:
        return "Penalty";
    case LimitsCall::Kind::Disqualified:
        return "Disqualified";
    case LimitsCall::Kind::LapDeleted:
        return "Lap deleted";
    case LimitsCall::Kind::Cleared:
        return "Cleared";
    case LimitsCall::Kind::NoAdvantage:
        break;
    }
    return "No action";
}

std::optional<LimitsMeter> meterOf(const LimitsReading& limits, bool race) {
    if (!race || limits.of <= 0)
        return std::nullopt;
    if (limits.quarters)
        return LimitsMeter{.points = js::toFixed(limits.points, 2) + "/" + js::toFixed(limits.of, 1)};
    return LimitsMeter{.filled = static_cast<int>(std::floor(limits.points)), .of = limits.of, .points = {}};
}

} // namespace

std::optional<LimitsNotice> limitsNotice(const LimitsReading& limits, bool offTrack, bool race,
                                         RaceMessages shows) {
    using Stage = LimitsReading::Pending::Stage;
    using Call = LimitsCall::Kind;
    const auto& pending = limits.pending;
    if (pending && pending->stage == Stage::GiveBack) {
        LimitsNotice out;
        out.kind = LimitsNotice::Kind::GiveBack;
        out.place = pending->place.has_value();
        out.badge = out.place ? "Illegal overtake" : "Track limits";
        out.text = pending->place    ? "Drop to P" + std::to_string(*pending->place)
                   : pending->gained ? "Give back " + js::toFixed(*pending->gained, 2) + " s"
                                     : "Slow down";
        out.left = js::toFixed(pending->left, 1) + " s";
        out.progress = pending->progress;
        return out;
    }
    if (const LimitsCall* call = limits.call.get()) {
        const bool free = call->kind == Call::Cleared || call->kind == Call::NoAdvantage;
        if (shows == RaceMessages::All || !free) {
            LimitsNotice out;
            out.kind = LimitsNotice::Kind::Call;
            out.call = call->kind;
            out.badge = wordOf(call->kind);
            out.text = call->text;
            out.detail = call->detail;
            if (call->kind == Call::Warning || call->kind == Call::FinalWarning ||
                call->kind == Call::Penalty)
                out.meter = meterOf(limits, race);
            return out;
        }
    }
    if ((offTrack || (pending && pending->stage != Stage::Off)) && shows == RaceMessages::All) {
        LimitsNotice out;
        out.text = "Track limits";
        out.detail = offTrack ? "Off track" : "Under review";
        out.meter = meterOf(limits, race);
        return out;
    }
    return std::nullopt;
}

LimitsFoot limitsFoot(const LimitsReading& limits) {
    constexpr int kMostSquares = 6;
    const int of = std::max(1, limits.of);
    LimitsFoot out;
    if (limits.penalty > 0.0)
        out.penalty = "+" + js::text(limits.penalty) + "s";
    out.count = js::text(limits.points) + "/" + std::to_string(of);
    out.any = limits.points > 0.0;
    if (of <= kMostSquares) {
        out.squares = of;
        out.filled = static_cast<int>(std::ceil(limits.points));
    }
    return out;
}

} // namespace lcd::hud
