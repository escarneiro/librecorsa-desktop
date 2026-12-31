#include "hud/race_control.hpp"

#include "core/js_text.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace lcd::hud {

namespace {

std::string flagWords(RaceCall::Flag flag) {
    switch (flag) {
    case RaceCall::Flag::SafetyCar:
    case RaceCall::Flag::SafetyCarEnding:
        return "VSC";
    case RaceCall::Flag::DoubleYellow:
        return "double yellow";
    case RaceCall::Flag::Yellow:
    case RaceCall::Flag::None:
        break;
    }
    return "yellow";
}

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
    case RaceFault::MissedStops:
        return call.limit == 1.0 ? "Missed required pit stop"
                                 : "Missed " + js::toFixed(call.limit, 0) + " required pit stops";
    case RaceFault::MissedCompound:
        return "Two dry tyre compounds not used";
    case RaceFault::TrackLimits:
        return "Track limits";
    case RaceFault::Damage:
        return "Damage";
    case RaceFault::Passed:
        return "Overtaking under " + flagWords(call.flag) + " · " + other;
    case RaceFault::BlueFlag:
        return "Ignoring blue flag · " + other;
    case RaceFault::TooFast:
        return "VSC delta infringement";
    case RaceFault::TooFastAtEnd:
        return "VSC delta negative at green flag";
    case RaceFault::None:
        break;
    }
    return {};
}

RaceCallText noteText(const RaceCall& call) {
    switch (call.note) {
    case RaceCall::Note::Truce:
        return {"Lap 1: no contact", call.limit > 0.0 ? "Cars pass through each other for the first " +
                                                            js::toFixed(call.limit, 0) + " km"
                                                      : "Cars pass through each other until lap 2"};
    case RaceCall::Note::TruceEnds:
        return {"Contact on in " + js::toFixed(call.limit, 0), "Cars stop passing through each other"};
    case RaceCall::Note::TruceOver:
        return {"Contact on", "Cars can touch each other from here"};
    case RaceCall::Note::Back:
        return {"Back in the race", "On lap " + js::toFixed(call.limit, 0)};
    case RaceCall::Note::NewDriver:
        return {"Ghosted for this race", "The first online races of a new driver are ghosted"};
    case RaceCall::Note::LetThrough:
        return {"Ghosted for this race", "Safety rating too low: clean races will restore it"};
    case RaceCall::Note::None:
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
        if (call.why == RaceFault::Passed)
            return {"Overtake under " + flagWords(call.flag), "Give the place back to " + other};
        if (call.why == RaceFault::BlueFlag)
            return {"Blue flag warning", "Let " + other + " through"};
        return {player ? "Warning" : name() + " · Warning", whyOf(call, other)};
    case RaceCall::Kind::NoAction:
        return {call.why == RaceFault::Passed ? "Position handed back" : "Racing incident",
                "No further action"};
    case RaceCall::Kind::Flag:
        switch (call.flag) {
        case RaceCall::Flag::SafetyCar:
            return {"Virtual Safety Car", "Maintain positive delta · no overtaking"};
        case RaceCall::Flag::SafetyCarEnding:
            return {"VSC ending", "Hold positive delta · prepare for green"};
        case RaceCall::Flag::DoubleYellow:
            return {"Double yellow", "Car stopped ahead · slow down, no overtaking"};
        case RaceCall::Flag::Yellow:
        case RaceCall::Flag::None:
            return {"Yellow flag", "Incident ahead · no overtaking"};
        }
        break;
    case RaceCall::Kind::Green:
        if (call.flag == RaceCall::Flag::SafetyCar)
            return {"Green flag", "Track clear · racing resumes"};
        return {"Track clear", {}};
    case RaceCall::Kind::Note:
        return noteText(call);
    case RaceCall::Kind::Out:
        return {player ? "You are out of the race" : name() + " is out of the race", whyOf(call, other)};
    }
    return {};
}

const RaceCall* firstCall(std::span<const RaceCall> calls, RaceMessages shows) {
    const auto it = std::ranges::find_if(calls, [shows](const RaceCall& call) {
        return shows == RaceMessages::All ||
               (call.kind != RaceCall::Kind::NoAction && call.kind != RaceCall::Kind::Flag &&
                call.kind != RaceCall::Kind::Green && call.kind != RaceCall::Kind::Note);
    });
    return it == calls.end() ? nullptr : &*it;
}

SafetyCarPlate safetyCarPlate(const SafetyCar::Shown& shown) {
    constexpr double kDanger = -0.5;
    SafetyCarPlate out;
    out.word = shown.ending ? "VSC ending" : "VSC";
    out.spare = (shown.spare >= 0.0 ? "+" : "−") + js::toFixed(std::abs(shown.spare), 2) + "s";
    out.tooFast = shown.spare < 0.0;
    out.danger = shown.spare < kDanger;
    out.cue = out.danger          ? "Slow down"
              : shown.grace > 0.0 ? "Slow to target"
              : shown.ending      ? "Prepare for green"
                                  : "No overtaking";
    return out;
}

std::optional<FlagChip> flagChip(Yellow yellow, const std::optional<BlueFlags::Shown>& blue,
                                 RaceMessages shows,
                                 const std::function<std::string(std::size_t)>& nameOf) {
    if (yellow != Yellow::None && shows == RaceMessages::All) {
        const bool isDouble = yellow == Yellow::Double;
        return FlagChip{.flag = isDouble ? FlagChip::Flag::DoubleYellow : FlagChip::Flag::Yellow,
                        .text = isDouble ? "Slow down · no overtaking" : "No overtaking"};
    }
    if (!blue)
        return std::nullopt;
    const std::string through = "Let " + nameOf(blue->car) + " through";
    return FlagChip{.flag = FlagChip::Flag::Blue,
                    .text = blue->warned ? "Yield now · " + through : through,
                    .urgent = blue->warned};
}

BlueFlagCue::Heard BlueFlagCue::update(double now, const std::optional<BlueFlags::Shown>& blue) {
    constexpr double kNotAgainFor = 6.0;
    const auto before = std::exchange(before_, blue);
    if (!blue)
        return Heard::Nothing;
    if (!before || before->car != blue->car) {
        if (last_ && now - *last_ < kNotAgainFor)
            return Heard::Nothing;
        last_ = now;
        return Heard::ChimeAndCall;
    }
    return blue->warned && !before->warned ? Heard::Chime : Heard::Nothing;
}

std::string limitsWord(LimitsCall::Kind kind) {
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

std::optional<LimitsMeter> limitsMeter(const LimitsReading& limits, bool race) {
    if (!race || limits.of <= 0)
        return std::nullopt;
    if (limits.quarters)
        return LimitsMeter{.points = js::toFixed(limits.points, 2) + "/" + js::toFixed(limits.of, 1)};
    return LimitsMeter{.filled = static_cast<int>(std::floor(limits.points)), .of = limits.of, .points = {}};
}

std::optional<LimitsNotice> limitsNotice(const LimitsReading& limits, bool offTrack, bool race,
                                         RaceMessages shows, const std::optional<PassOwed>& owed) {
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
    if (owed) {
        LimitsNotice out;
        out.kind = LimitsNotice::Kind::GiveBack;
        out.place = true;
        out.passed = owed->pass.isDouble ? Yellow::Double : Yellow::Single;
        out.badge = "Overtake under yellow";
        out.text = "Give place back to " + owed->name;
        out.left = js::toFixed(owed->pass.left, 1) + " s";
        out.progress = owed->pass.share;
        return out;
    }
    if (const LimitsCall* call = limits.call.get()) {
        const bool free = call->kind == Call::Cleared || call->kind == Call::NoAdvantage;
        if (shows == RaceMessages::All || !free) {
            LimitsNotice out;
            out.kind = LimitsNotice::Kind::Call;
            out.call = call->kind;
            out.badge = limitsWord(call->kind);
            out.text = call->text;
            out.detail = call->detail;
            if (call->kind == Call::Warning || call->kind == Call::FinalWarning ||
                call->kind == Call::Penalty)
                out.meter = limitsMeter(limits, race);
            return out;
        }
    }
    if ((offTrack || (pending && pending->stage != Stage::Off)) && shows == RaceMessages::All) {
        LimitsNotice out;
        out.text = "Track limits";
        out.detail = offTrack ? "Off track" : "Under review";
        out.meter = limitsMeter(limits, race);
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
