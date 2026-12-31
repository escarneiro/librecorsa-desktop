#include "hud/race_control.hpp"

#include <doctest/doctest.h>

#include <memory>
#include <string>
#include <vector>

/// What of race control's and the track limits' calls the screen shows (cases of the web's
/// `verify-race-notices.ts` and what its `RaceControlBanner.tsx` and `BladeOrder.tsx` draw)
namespace {

using namespace lcd;
using hud::LimitsMeter;
using hud::LimitsNotice;
using hud::RaceMessages;
using Stage = LimitsReading::Pending::Stage;
using Call = LimitsCall::Kind;

LimitsReading reading(double points, int of, bool quarters) {
    LimitsReading out;
    out.points = points;
    out.of = of;
    out.quarters = quarters;
    return out;
}

LimitsReading called(Call kind, LimitsReading out = reading(2.0, 4, false)) {
    out.call = std::make_shared<const LimitsCall>(LimitsCall{kind, "said", "why"});
    return out;
}

LimitsReading owing(std::optional<double> gained, std::optional<std::size_t> place) {
    LimitsReading out = called(Call::Warning);
    out.pending = LimitsReading::Pending{
        .stage = Stage::GiveBack, .gained = gained, .place = place, .progress = 0.4, .left = 3.26};
    return out;
}

} // namespace

TEST_CASE("only penalties: a call without one doesn't hide the penalty under it") {
    std::vector<RaceCall> calls(3);
    calls[0].kind = RaceCall::Kind::NoAction;
    calls[1].kind = RaceCall::Kind::Penalty;
    calls[2].kind = RaceCall::Kind::Investigation;
    CHECK(hud::firstCall(calls, RaceMessages::All) == &calls[0]);
    CHECK(hud::firstCall(calls, RaceMessages::Penalties) == &calls[1]);
    for (const auto kind : {RaceCall::Kind::Investigation, RaceCall::Kind::Penalty, RaceCall::Kind::Warning,
                            RaceCall::Kind::Out}) {
        calls[0].kind = kind;
        CHECK(hud::firstCall(calls, RaceMessages::Penalties) == &calls[0]);
    }
    CHECK(hud::firstCall(std::vector(1, RaceCall{.kind = RaceCall::Kind::NoAction}),
                         RaceMessages::Penalties) == nullptr);
    CHECK(hud::firstCall({}, RaceMessages::All) == nullptr);
}

TEST_CASE("what is owed comes before any call, whatever shows") {
    for (const auto shows : {RaceMessages::All, RaceMessages::Penalties}) {
        const auto place = hud::limitsNotice(owing(0.31, 5), false, true, shows);
        REQUIRE(place);
        CHECK(place->kind == LimitsNotice::Kind::GiveBack);
        CHECK(place->place);
        CHECK(place->badge == "Illegal overtake");
        CHECK(place->text == "Drop to P5");
        CHECK(place->left == "3.3 s");
        CHECK(place->progress == 0.4);
        const auto time = hud::limitsNotice(owing(0.314, {}), true, true, shows);
        CHECK(!time->place);
        CHECK(time->badge == "Track limits");
        CHECK(time->text == "Give back 0.31 s");
        CHECK(hud::limitsNotice(owing({}, {}), true, true, shows)->text == "Slow down");
    }
}

TEST_CASE("a decision: its badge, its words, and how far it is to the next penalty") {
    const auto shown = [](Call kind) {
        return hud::limitsNotice(called(kind), true, true, RaceMessages::All);
    };
    CHECK(shown(Call::Warning)->badge == "Warning");
    CHECK(shown(Call::FinalWarning)->badge == "Final warning");
    CHECK(shown(Call::Penalty)->badge == "Penalty");
    CHECK(shown(Call::Disqualified)->badge == "Disqualified");
    CHECK(shown(Call::LapDeleted)->badge == "Lap deleted");
    CHECK(shown(Call::Cleared)->badge == "Cleared");
    CHECK(shown(Call::NoAdvantage)->badge == "No action");
    for (const Call kind : {Call::Warning, Call::FinalWarning, Call::Penalty}) {
        const auto notice = shown(kind);
        CHECK(notice->kind == LimitsNotice::Kind::Call);
        CHECK(notice->call == kind);
        CHECK(notice->text == "said");
        CHECK(notice->detail == "why");
        CHECK(notice->meter == LimitsMeter{.filled = 2, .of = 4, .points = {}});
    }
    for (const Call kind : {Call::Disqualified, Call::LapDeleted, Call::Cleared, Call::NoAdvantage})
        CHECK(!shown(kind)->meter);

    // Quarter points don't fit dots
    const auto quarters =
        hud::limitsNotice(called(Call::Warning, reading(2.75, 5, true)), false, true, RaceMessages::All);
    CHECK(quarters->meter == LimitsMeter{.points = "2.75/5.0"});
    // Alone nobody counts them, nor where the limits are off
    CHECK(!hud::limitsNotice(called(Call::Warning), false, false, RaceMessages::All)->meter);
    CHECK(!hud::limitsNotice(called(Call::Penalty, reading(0.0, 0, false)), false, true, RaceMessages::All)
               ->meter);
}

TEST_CASE("only penalties: what cost nothing, and being off the track, don't show") {
    const auto kind = [](const LimitsReading& limits, bool off, RaceMessages shows) {
        const auto notice = hud::limitsNotice(limits, off, true, shows);
        return notice ? std::optional(notice->kind) : std::nullopt;
    };
    for (const Call free : {Call::Cleared, Call::NoAdvantage}) {
        CHECK(kind(called(free), false, RaceMessages::All) == LimitsNotice::Kind::Call);
        CHECK(!kind(called(free), true, RaceMessages::Penalties));
    }
    for (const Call costs :
         {Call::Warning, Call::FinalWarning, Call::Penalty, Call::Disqualified, Call::LapDeleted})
        CHECK(kind(called(costs), false, RaceMessages::Penalties) == LimitsNotice::Kind::Call);

    LimitsReading limits = reading(1.0, 4, false);
    CHECK(!kind(limits, false, RaceMessages::All));
    CHECK(kind(limits, true, RaceMessages::All) == LimitsNotice::Kind::OffTrack);
    CHECK(!kind(limits, true, RaceMessages::Penalties));
    CHECK(hud::limitsNotice(limits, true, true, RaceMessages::All)->detail == "Off track");
    CHECK(hud::limitsNotice(limits, true, true, RaceMessages::All)->text == "Track limits");
    CHECK(hud::limitsNotice(limits, true, true, RaceMessages::All)->meter ==
          LimitsMeter{.filled = 1, .of = 4, .points = {}});
    // Back on it, and not decided yet
    limits.pending = LimitsReading::Pending{.stage = Stage::Judging};
    CHECK(hud::limitsNotice(limits, false, true, RaceMessages::All)->detail == "Under review");
    limits.pending->stage = Stage::Off;
    CHECK(!kind(limits, false, RaceMessages::All));
}

TEST_CASE("the order window's foot counts towards the next penalty") {
    CHECK(hud::limitsFoot(reading(0.0, 3, false)) ==
          hud::LimitsFoot{.penalty = {}, .count = "0/3", .any = false, .squares = 3, .filled = 0});
    LimitsReading limits = reading(2.75, 5, true);
    limits.penalty = 15.0;
    CHECK(hud::limitsFoot(limits) ==
          hud::LimitsFoot{.penalty = "+15s", .count = "2.75/5", .any = true, .squares = 5, .filled = 3});
    // Where nobody counts, and where the squares would be too many
    CHECK(hud::limitsFoot(reading(0.0, 0, false)).count == "0/1");
    CHECK(hud::limitsFoot(reading(1.0, 6, false)).squares == 6);
    CHECK(hud::limitsFoot(reading(1.0, 7, false)).squares == 0);
}

TEST_CASE("what race control says of flags") {
    using Kind = RaceCall::Kind;
    using Flag = RaceCall::Flag;
    const auto said = [](Kind kind, Flag flag, RaceFault why = RaceFault::None, double seconds = 0.0) {
        const RaceCall call{
            .kind = kind, .car = 0, .other = std::size_t{1}, .why = why, .flag = flag, .seconds = seconds};
        const hud::RaceCallText out =
            hud::raceCallText(call, true, [](std::size_t car) { return car == 1 ? "ABA" : "YOU"; });
        return out.text + " | " + out.detail;
    };
    CHECK(said(Kind::Flag, Flag::Yellow) == "Yellow flag | Incident ahead · no overtaking");
    CHECK(said(Kind::Flag, Flag::DoubleYellow) ==
          "Double yellow | Car stopped ahead · slow down, no overtaking");
    CHECK(said(Kind::Flag, Flag::SafetyCar) ==
          "Virtual Safety Car | Maintain positive delta · no overtaking");
    CHECK(said(Kind::Flag, Flag::SafetyCarEnding) ==
          "VSC ending | Hold positive delta · prepare for green");
    CHECK(said(Kind::Green, Flag::SafetyCar) == "Green flag | Track clear · racing resumes");
    CHECK(said(Kind::Green, Flag::None) == "Track clear | ");
    CHECK(said(Kind::Warning, Flag::Yellow, RaceFault::Passed) ==
          "Overtake under yellow | Give the place back to ABA");
    CHECK(said(Kind::Warning, Flag::DoubleYellow, RaceFault::Passed) ==
          "Overtake under double yellow | Give the place back to ABA");
    CHECK(said(Kind::Warning, Flag::SafetyCar, RaceFault::Passed) ==
          "Overtake under VSC | Give the place back to ABA");
    CHECK(said(Kind::NoAction, Flag::None, RaceFault::Passed) ==
          "Position handed back | No further action");
    CHECK(said(Kind::NoAction, Flag::None) == "Racing incident | No further action");
    CHECK(said(Kind::Penalty, Flag::DoubleYellow, RaceFault::Passed, 5.0) ==
          "5 s time penalty | Overtaking under double yellow · ABA");
    CHECK(said(Kind::Penalty, Flag::SafetyCar, RaceFault::Passed, 5.0) ==
          "5 s time penalty | Overtaking under VSC · ABA");
    CHECK(said(Kind::Warning, Flag::None, RaceFault::BlueFlag) == "Blue flag warning | Let ABA through");
    CHECK(said(Kind::Penalty, Flag::None, RaceFault::BlueFlag, 5.0) ==
          "5 s time penalty | Ignoring blue flag · ABA");
    CHECK(said(Kind::Penalty, Flag::None, RaceFault::TooFast, 5.0) ==
          "5 s time penalty | VSC delta infringement");
    CHECK(said(Kind::Penalty, Flag::None, RaceFault::TooFastAtEnd, 5.0) ==
          "5 s time penalty | VSC delta negative at green flag");
    CHECK(said(Kind::Penalty, Flag::None, RaceFault::MissedCompound, 30.0) ==
          "30 s time penalty | Two dry tyre compounds not used");
    const auto missed = [](double stops) {
        const RaceCall call{.kind = Kind::Penalty, .why = RaceFault::MissedStops, .limit = stops};
        return hud::raceCallText(call, true, [](std::size_t) { return "YOU"; }).detail;
    };
    CHECK(missed(1.0) == "Missed required pit stop");
    CHECK(missed(2.0) == "Missed 2 required pit stops");
    for (const Kind kind : {Kind::Flag, Kind::Green}) {
        const std::vector calls{RaceCall{.kind = kind}, RaceCall{.kind = Kind::Penalty}};
        CHECK(hud::firstCall(calls, RaceMessages::All) == &calls[0]);
        CHECK(hud::firstCall(calls, RaceMessages::Penalties) == &calls[1]);
    }
}

TEST_CASE("a place taken under a yellow is asked back, after what the track limits ask for") {
    const hud::PassOwed owed{{.car = 1, .isDouble = false, .left = 6.26, .share = 0.7}, "ABA"};
    for (const auto shows : {RaceMessages::All, RaceMessages::Penalties}) {
        const auto notice = hud::limitsNotice(called(Call::Warning), true, true, shows, owed);
        REQUIRE(notice);
        CHECK(notice->kind == LimitsNotice::Kind::GiveBack);
        CHECK(notice->passed == Yellow::Single);
        CHECK(notice->badge == "Overtake under yellow");
        CHECK(notice->text == "Give place back to ABA");
        CHECK(notice->left == "6.3 s");
        CHECK(notice->progress == 0.7);
    }
    hud::PassOwed twice = owed;
    twice.pass.isDouble = true;
    CHECK(hud::limitsNotice({}, false, true, RaceMessages::All, twice)->passed == Yellow::Double);
    const auto theirs = hud::limitsNotice(owing(0.31, 5), false, true, RaceMessages::All, owed);
    CHECK(theirs->text == "Drop to P5");
    CHECK(theirs->passed == Yellow::None);
}

TEST_CASE("the blue flag is called for a new car, not again soon, and chimes at a warning") {
    using Shown = BlueFlags::Shown;
    using Heard = hud::BlueFlagCue::Heard;
    hud::BlueFlagCue cue;
    CHECK(cue.update(0.0, {}) == Heard::Nothing);
    CHECK(cue.update(1.0, Shown{3, false}) == Heard::ChimeAndCall);
    CHECK(cue.update(1.1, Shown{3, false}) == Heard::Nothing);
    CHECK(cue.update(2.0, Shown{3, true}) == Heard::Chime);
    CHECK(cue.update(2.1, Shown{3, true}) == Heard::Nothing);
    // It comes straight back
    CHECK(cue.update(3.0, {}) == Heard::Nothing);
    CHECK(cue.update(6.9, Shown{3, false}) == Heard::Nothing);
    // Warned at once with a new car: only the one, and that not soon after the last
    CHECK(cue.update(6.95, Shown{4, true}) == Heard::Nothing);
    CHECK(cue.update(6.97, Shown{4, true}) == Heard::Nothing);
    CHECK(cue.update(6.98, {}) == Heard::Nothing);
    CHECK(cue.update(7.0, Shown{4, true}) == Heard::ChimeAndCall);
    CHECK(cue.update(7.1, Shown{4, true}) == Heard::Nothing);
    CHECK(cue.update(13.0, Shown{5, false}) == Heard::ChimeAndCall);
}
