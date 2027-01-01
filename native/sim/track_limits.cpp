#include "sim/track_limits.hpp"

#include "core/js_text.hpp"
#include "core/jsmath.hpp"
#include "sim/lap_ring.hpp"
#include "sim/track_data.hpp"
#include "sim/vehicle_parts.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <utility>

namespace lcd {

namespace {

/// Off the track for less than this is nothing (s)
constexpr double kTouch = 0.12;
/// Back on it for so long is back, and so much later its speed shows in what it gained (s)
constexpr double kBack = 0.15;
constexpr double kSettles = 1.0;
/// Gained more than this, on the outside and the inside of a corner (s)
constexpr double kGain = 0.1;
constexpr double kInsideGain = 0.03;
/// Time to give it back (s)
constexpr double kGiveBack = 6.0;
/// The same for a place, once the car has kept it for a moment (s)
constexpr double kKeepsPlace = 3.0;
constexpr double kPlaceBack = 15.0;
/// By the older rules, from the start
constexpr double kClassicPlaceBack = 10.0;
/// More throttle than this, and no more brake, isn't lifting
constexpr double kLiftedThrottle = 0.6;
constexpr double kLiftedBrake = 0.15;
/// Less throttle than this pays back, for as long as the car was off the track, within these limits (s)
constexpr double kPaysThrottle = 0.3;
constexpr double kPaysLeast = 0.6;
constexpr double kPaysMost = 2.0;
/// A bend this tight has an inside (1/m)
constexpr double kBend = 1.0 / 450.0;
/// How long the HUD says it (ms)
constexpr double kSays = 4200.0;
/// Contact with barriers is one until the car was clear of them for so long, and costs a race's point again
/// each time that it has gone on for so long (s)
constexpr double kClearOfWall = 3.0;
/// Whoever was touched so long before it left the track was pushed off (s)
constexpr double kPushedOff = 2.0;
/// Slower than this nobody races (m/s)
constexpr double kRaces = 8.0;
/// Outside a race, and only for show: nobody counts there
constexpr int kStrikesShown = 3;

/// A cut course costs what it saved and this much more, at least and at most so much (s). No real cut saves
/// more: beyond that the car has got onto another part of the lap
constexpr double kCutMore = 5.0;
constexpr double kCutLeast = 10.0;
constexpr double kCutMost = 30.0;
/// One time off the track this bad is a penalty at once: points, m cut, s gained
constexpr double kBigPoints = 3.0;
constexpr double kHugePoints = 8.0;
constexpr double kBigCut = 18.0;
constexpr double kBigGain = 2.0;
/// From here on the way was shorter (m)
constexpr double kShorter = 1.5;
/// s, at the points allowed and at twice as many
constexpr std::array kPenalties{5, 10};
constexpr int kClassicWarnings = 3;
/// s, the first time and after that
constexpr double kClassicFirst = 3.0;
constexpr double kClassicNext = 5.0;
constexpr double kPlacePenalty = 5.0;
constexpr double kPlacesPenalty = 10.0;
/// Braking hard at speed (m/s)
constexpr double kBrakes = 0.15;
constexpr double kBrakesAt = 18.0;

std::string seconds(double s) {
    return js::toFixed(s, 1);
}

/// @returns those before the player's car, if anybody knows the others
std::optional<std::vector<std::size_t>> before(const LimitsFrame& f) {
    if (!f.rivals || !f.position)
        return std::nullopt;
    std::vector<std::size_t> out;
    for (const LimitsRival& rival : *f.rivals)
        if (rival.position < *f.position)
            out.push_back(rival.car);
    return out;
}

} // namespace

bool openWheelRules(std::string_view carClass, std::string_view preset) {
    return preset == "open_wheel" || (preset != "endurance_sprint" && (carClass == "f1" || carClass == "fs"));
}

LimitsRules limitsRules(std::string_view carClass, std::string_view preset, std::string_view limits) {
    const bool open = openWheelRules(carClass, preset);
    using Scoring = LimitsRules::Scoring;
    if (preset == "classic" && limits != "off")
        return {.scoring = Scoring::Classic, .allowed = kClassicWarnings};
    return {.scoring = limits == "off" ? Scoring::Off
                       : open          ? Scoring::Strikes
                                       : Scoring::Points,
            .allowed = open ? 4 : 5};
}

double cutPoints(const TrackCut& cut) {
    const double gained = cut.gained.value_or(0.0);
    // Flat out through a chicane, time lost is no excuse
    const bool chicane = cut.bends > 0.35 && gained > -0.1 && cut.throttle > 0.45;
    double points = 0.0;
    if (gained > 0.0)
        points = 1.85 * gained + 0.55 * js::pow(js::max(0.0, gained - 0.5), 2.0);
    else if (gained <= -0.02 && !chicane)
        points = 0.75 * gained;
    if (cut.shorter >= kShorter)
        points += 0.14 * (cut.shorter - kShorter);
    double share = 0.5 + 0.5 * clamp(cut.throttle, 0.0, 1.0);
    if (cut.braked && gained > 0.0)
        share *= 1.25;
    if (cut.faster > 1.5)
        share *= 1.15;
    const double all = js::max(0.0, points * clamp(share, 0.5, 1.35));
    return all < 0.15 ? 0.0 : js::round(all / 0.25) * 0.25;
}

double lastCornerFrom(double length, std::span<const Turn> turns, bool hillClimb) {
    constexpr double kBefore = 120.0;
    constexpr double kWithoutCorners = 450.0;
    if (hillClimb || !(length > 0.0))
        return std::numeric_limits<double>::infinity();
    double last = 0.0;
    for (const Turn& turn : turns)
        if (turn.s > last && turn.s < length)
            last = turn.s;
    return clamp(last > 0.0 ? last - kBefore : length - kWithoutCorners, length * 2.0 / 3.0, length);
}

double secondsBetween(std::span<const double> speeds, double length, double from, double to) {
    constexpr double kSlowest = 5.0;
    const double apart = length / static_cast<double>(speeds.size());
    const double start = wrap(from, length);
    const double way = wrap(wrap(to, length) - start, length);
    double out = 0.0;
    for (double d = 0.0; d < way; d += apart) {
        const auto at = static_cast<std::size_t>(std::floor(wrap(start + d, length) / apart));
        out += js::min(apart, way - d) / js::max(kSlowest, speeds[at % speeds.size()]);
    }
    return out;
}

void TrackLimits::reset(std::optional<LimitsRules> rules) {
    TrackLimits anew(length_, std::move(compare_));
    anew.rules_ = rules;
    *this = std::move(anew);
}

void TrackLimits::say(LimitsCall::Kind kind, std::string text, std::string detail, bool wall) {
    call_ = std::make_shared<const LimitsCall>(
        LimitsCall{.kind = kind, .text = std::move(text), .detail = std::move(detail), .wall = wall});
    calledAt_ = now_;
}

bool LimitsRival::races() const {
    return !inPits && !out && !offTrack && !hazard && !(speed && *speed < kRaces);
}

std::optional<TrackLimits::Verdict> TrackLimits::watch(const LimitsFrame& f) {
    judged_ = f.judged;
    now_ += f.seconds;
    if (f.touched) {
        touchedAt_ = now_;
        if (away_ && away_->stage == Stage::Off)
            away_->pushed = true;
    }
    const bool touched = touchesWall(f);
    const bool started = lapStarts(f);
    if (cutsCourse(f)) {
        const bool counted = !inRace() && outsideRace(f, started, false);
        if (!inRace() && !counted)
            strikes_++;
        away_.reset();
        say(LimitsCall::Kind::LapDeleted, "Course cut · lap deleted",
            inRace() ? "Time penalty applied once back on track" : "Left the course");
        if (inRace())
            cutFrom_ = onRoad_.value_or(Spot{f.s, now_});
        cutAt_ = now_;
        afterCut_ = f.offTrack;
        if (inRace() && !f.offTrack)
            return cutPenalty(f);
        return Verdict{Verdict::Kind::LapDeleted, f.lap};
    }
    if (afterCut_) {
        if (!f.offTrack) {
            afterCut_ = false;
            if (cutFrom_)
                return cutPenalty(f);
        } else if (inRace()) {
            return {};
        }
    }
    if (!inRace())
        return outsideRace(f, started, touched);
    if (const Judged wall = wallInRace(f, started, touched))
        return wall;
    if (rules_->scoring == LimitsRules::Scoring::Off || disqualified_) {
        away_.reset();
        return {};
    }
    if (!f.judged) {
        // Whoever is back on the track still owes: that waits until the player drives again
        if (away_ && away_->stage == Stage::Off)
            away_.reset();
        return {};
    }
    if (!away_) {
        if (f.offTrack)
            away_ = Away{.began = now_,
                         .lap = f.lap,
                         .behindBest = f.behindBest,
                         .position = position_ ? position_ : f.position,
                         .before = before_ ? before_ : before(f),
                         .pushed = touchedAt_ && now_ - *touchedAt_ <= kPushedOff,
                         .leastThrottle = f.throttle,
                         .mostBrake = f.brake,
                         .left = kGiveBack,
                         .lastS = f.s,
                         .leftAt = f.speed,
                         .x = f.x,
                         .z = f.z};
        else if (f.position) {
            position_ = f.position;
            before_ = before(f);
        }
        return {};
    }

    Away& away = *away_;
    moved_ = wrapHalf(f.s - away.lastS.value_or(f.s), length_);
    away.lastS = f.s;
    if (away.followed) {
        away.inner += moved_ * js::max(0.0, 1.0 - std::abs(f.curvature) * f.halfWidth);
        away.driven += js::hypot(f.x - away.x, f.z - away.z);
    }
    away.x = f.x;
    away.z = f.z;
    if (away.stage == Stage::Off)
        return off(f);
    if (f.offTrack) {
        // Off again before it was decided: all of it is one, and judged anew
        away.stage = Stage::Off;
        away.back = 0.0;
        away.gained.reset();
        return {};
    }
    return away.stage == Stage::Judging ? judge(f) : givesBack(f);
}

/// @return whether it has just begun
bool TrackLimits::touchesWall(const LimitsFrame& f) {
    const std::optional<double> before = std::exchange(wall_, f.wall);
    if (!before || f.wallRule == LimitsFrame::WallRule::None || !f.judged) {
        touches_.clear();
        onWall_ = touchesNow_ = false;
        return false;
    }
    touchesNow_ = f.wall > *before;
    if (touchesNow_)
        touches_.push_back(now_);
    while (!touches_.empty() && touches_.front() <= now_ - kClearOfWall)
        touches_.pop_front();
    if (touchesNow_ && !onWall_) {
        onWall_ = true;
        struckAt_ = now_;
        struckLap_.reset();
        return true;
    }
    if (touches_.empty())
        onWall_ = false;
    return false;
}

void TrackLimits::goBack(const Back& back) {
    now_ = js::max(0.0, now_ - js::max(0.0, back.seconds));
    if (touchedAt_ && *touchedAt_ > now_)
        touchedAt_.reset();
    if (away_ && away_->began > now_) {
        away_.reset();
    } else if (away_) {
        away_->lastS.reset();
        away_->followed = false;
        away_->inner = away_->driven = 0.0;
    }
    if (cutFrom_ && cutAt_ > now_) {
        cutFrom_.reset();
        afterCut_ = false;
    }
    if (nextLap_ && nextLapAt_ > now_)
        nextLap_ = nextForWall_ = false;
    const bool nextToo = !inRace() && (back.overLine || back.lastCorner);
    if (nextToo && !nextLap_) {
        nextLap_ = true;
        nextLapAt_ = now_;
    }
    lap_.reset();
    wasOff_ = false;
    lastS_.reset();
    cuts_.reset();
    onRoad_.reset();
    wall_.reset();
    touches_.clear();
    onWall_ = touchesNow_ = false;
    say(LimitsCall::Kind::LapDeleted, "Flashback · lap deleted",
        nextToo ? "Current & next lap invalidated" : "Current lap invalidated");
}

bool TrackLimits::lapStarts(const LimitsFrame& f) {
    const bool started = lap_ && (f.lap != *lap_ || f.lapTime < lapTime_);
    lap_ = f.lap;
    lapTime_ = f.lapTime;
    return started;
}

bool TrackLimits::cutsCourse(const LimitsFrame& f) {
    const std::optional<double> before = std::exchange(lastS_, f.s);
    if (!before || !f.judged) {
        cuts_.reset();
        return false;
    }
    const bool cut = cuts_.update(wrapHalf(f.s - *before, length_), f.seconds);
    if (!cut && !f.offTrack && !cuts_.pending())
        onRoad_ = Spot{f.s, now_};
    return cut;
}

TrackLimits::Verdict TrackLimits::cutPenalty(const LimitsFrame& f) {
    const std::optional<Spot> from = std::exchange(cutFrom_, std::nullopt);
    std::optional<double> saved;
    if (from && compare_)
        if (const std::optional<double> usual = compare_(from->s, f.s))
            saved = *usual - (now_ - from->at);
    if (saved && *saved + kCutMore <= 0.0) {
        say(LimitsCall::Kind::LapDeleted, "Course cut · lap deleted", "No time gained");
        return {Verdict::Kind::LapDeleted, f.lap};
    }
    const double cost = js::min(kCutMost, js::max(kCutLeast, std::ceil(saved.value_or(0.0) + kCutMore)));
    penalty_ += cost;
    say(LimitsCall::Kind::Penalty, "Course cut · +" + seconds(cost) + "s time penalty",
        saved && *saved > 0.0 ? seconds(*saved) + " s gained" : "Lap deleted");
    return {Verdict::Kind::Penalty, f.lap};
}

std::optional<TrackLimits::Verdict> TrackLimits::outsideRace(const LimitsFrame& f, bool started,
                                                             bool touched) {
    const bool wasOff = std::exchange(wasOff_, f.offTrack && f.judged);
    if (!f.judged) {
        // The autopilot's lap isn't the player's
        if (started)
            nextLap_ = nextForWall_ = false;
        return {};
    }
    using Kind = LimitsCall::Kind;
    constexpr auto kDeleted = "Track limits · lap deleted";
    bool deleted = false;
    if (started && nextLap_) {
        deleted = true;
        if (nextForWall_)
            say(Kind::LapDeleted, "Wall contact · lap deleted", "Touched a barrier before the line", true);
        else
            say(Kind::LapDeleted, kDeleted, "Off before the line");
        nextLap_ = nextForWall_ = false;
    }
    if (f.offTrack) {
        if (!wasOff || (f.lastCorner && !nextLap_)) {
            deleted = true;
            say(Kind::LapDeleted, kDeleted, f.lastCorner ? "Next lap too" : "Off the track");
        }
        if (f.lastCorner) {
            nextLap_ = true;
            nextForWall_ = false;
            nextLapAt_ = now_;
        }
    }
    const bool nextToo =
        f.wallRule == LimitsFrame::WallRule::Lap && onWall_ && touchesNow_ && f.lastCorner && !nextLap_;
    if (nextToo) {
        nextLap_ = nextForWall_ = true;
        nextLapAt_ = now_;
    }
    if ((touched || nextToo) && !deleted) {
        deleted = true;
        say(Kind::LapDeleted, "Wall contact · lap deleted", nextToo ? "Next lap too" : "Touched a barrier",
            true);
    }
    if (!deleted)
        return {};
    strikes_++;
    return Verdict{Verdict::Kind::LapDeleted, f.lap};
}

std::optional<TrackLimits::Verdict> TrackLimits::wallInRace(const LimitsFrame& f, bool started,
                                                            bool touched) {
    if (!f.judged) {
        if (started)
            nextLap_ = nextForWall_ = false;
        return {};
    }
    if (disqualified_)
        return {};
    const Verdict deleted{Verdict::Kind::LapDeleted, f.lap};
    if (started && nextForWall_) {
        nextLap_ = nextForWall_ = false;
        // Whoever still rides along it goes on paying on this lap
        if (onWall_)
            struckLap_ = f.lap;
        say(LimitsCall::Kind::LapDeleted, "Wall contact · lap deleted", "Touched a barrier before the line",
            true);
        return deleted;
    }
    if (f.wallRule == LimitsFrame::WallRule::Lap && onWall_ && touchesNow_ && f.lastCorner && !nextForWall_) {
        nextLap_ = nextForWall_ = true;
        nextLapAt_ = now_;
    }
    const bool scored = rules_->scoring != LimitsRules::Scoring::Off;
    if (!touched) {
        // Only on a lap that it has cost already
        if (!scored || !onWall_ || !touchesNow_ || struckLap_ != f.lap || now_ - struckAt_ < kClearOfWall)
            return {};
        struckAt_ = now_;
        return charge(Reason::Wall, f.lap, 1.0);
    }
    struckLap_ = f.lap;
    if (!scored) {
        say(LimitsCall::Kind::LapDeleted, "Wall contact · lap deleted", "Touched a barrier", true);
        return deleted;
    }
    return charge(Reason::Wall, f.lap, 1.0);
}

std::optional<TrackLimits::Verdict> TrackLimits::off(const LimitsFrame& f) {
    Away& away = *away_;
    if (f.offTrack) {
        away.off += f.seconds;
        away.back = 0.0;
        away.leastThrottle = js::min(away.leastThrottle, f.throttle);
        away.mostBrake = js::max(away.mostBrake, f.brake);
        away.throttle += f.throttle * f.seconds;
        away.braked = away.braked || (f.brake > kBrakes && f.speed > kBrakesAt);
        away.bends += std::abs(f.curvature * moved_);
        away.inside = away.inside || (std::abs(f.curvature) > kBend && f.lateral * f.curvature > 0.0);
        return {};
    }
    away.back += f.seconds;
    if (away.back < kBack)
        return {};
    if (away.off < kTouch) {
        away_.reset();
        return {};
    }
    away.backAt = f.speed;
    away.shorter = js::max(0.0, away.inner - away.driven);
    away.stage = Stage::Judging;
    away.settles = 0.0;
    return {};
}

TrackLimits::Taken TrackLimits::takenBy(const Away& away, const LimitsFrame& f) {
    if (!away.position || !f.position)
        return {};
    if (!f.rivals || !away.before)
        return {.places = *f.position < *away.position ? *away.position - *f.position : 0};
    std::vector<std::size_t> from;
    for (const LimitsRival& rival : *f.rivals)
        if (rival.position > *f.position && rival.races() &&
            std::ranges::find(*away.before, rival.car) != away.before->end())
            from.push_back(rival.car);
    const std::size_t places = from.size();
    return {.places = places, .from = std::move(from)};
}

std::optional<TrackLimits::Verdict> TrackLimits::judge(const LimitsFrame& f) {
    Away& away = *away_;
    away.settles += f.seconds;
    if (away.settles < kSettles)
        return {};
    away.giveBack.reset();
    away.owedTo.reset();
    away.done = 0.0;
    if (Taken taken = takenBy(away, f); taken.places > 0 && !away.pushed) {
        away.reason = Reason::Overtook;
        away.giveBack = taken.from ? *f.position + taken.places : *away.position;
        away.owedTo = std::move(taken.from);
        away.places = static_cast<int>(taken.places);
        away.until.reset();
        away.stage = Stage::GiveBack;
        away.left = classic() ? kClassicPlaceBack : kKeepsPlace + kPlaceBack;
        return {};
    }

    std::optional<double> gained;
    if (away.behindBest && f.behindBest && f.lap == away.lap)
        gained = *away.behindBest - *f.behindBest;
    away.points = cutPoints({.gained = gained,
                             .shorter = away.shorter,
                             .throttle = away.throttle / js::max(1e-3, away.off),
                             .braked = away.braked,
                             .faster = away.backAt - away.leftAt,
                             .bends = away.bends});
    if (!classic() &&
        (away.points >= kBigPoints || away.shorter >= kBigCut || gained.value_or(0.0) >= kBigGain))
        return big(away.points >= kHugePoints ? 10.0 : 5.0, away.shorter, gained);
    // A chicane that was cut is cut, however slowly
    const bool cut =
        rules_->scoring == LimitsRules::Scoring::Points && away.points >= 0.25 && away.shorter >= kShorter;
    const auto nothing = [&] { return cut ? strike(Reason::Cut) : close(Verdict::Kind::NoAdvantage); };
    if (gained) {
        away.gained = gained;
        if (*gained <= (away.inside ? kInsideGain : kGain))
            return nothing();
        away.reason = away.inside ? Reason::Cut : Reason::Gained;
        away.until = away.behindBest;
    } else {
        if ((away.leastThrottle < kLiftedThrottle || away.mostBrake > kLiftedBrake) && !away.inside)
            return nothing();
        away.reason = away.inside ? Reason::Cut : Reason::DidNotLift;
        away.gained.reset();
        away.until.reset();
        away.owes = clamp(away.off, kPaysLeast, kPaysMost);
    }
    away.stage = Stage::GiveBack;
    away.left = kGiveBack;
    return {};
}

std::optional<TrackLimits::Verdict> TrackLimits::givesBack(const LimitsFrame& f) {
    Away& away = *away_;
    away.left -= f.seconds;
    if (away.giveBack) {
        if (away.owedTo && f.rivals) {
            // Not any more to one that is before it again, or doesn't race
            std::erase_if(*away.owedTo, [&](std::size_t car) {
                const auto it = std::ranges::find(*f.rivals, car, &LimitsRival::car);
                return it == f.rivals->end() || !f.position || it->position <= *f.position || !it->races();
            });
            if (away.owedTo->empty())
                return close(Verdict::Kind::Cleared);
        }
        if (f.position && *f.position >= *away.giveBack)
            return close(Verdict::Kind::Cleared);
    } else if (away.until && f.behindBest && f.lap == away.lap) {
        away.done = (*f.behindBest - (*away.until - *away.gained)) / js::max(1e-3, *away.gained);
        if (*f.behindBest >= *away.until)
            return close(Verdict::Kind::Cleared);
    } else {
        if (f.throttle < kPaysThrottle && f.brake < 0.5)
            away.done += f.seconds;
        if (!away.until && away.done >= away.owes)
            return close(Verdict::Kind::Cleared);
    }
    if (away.left > 0.0)
        return {};
    return strike(away.reason);
}

TrackLimits::Verdict TrackLimits::close(Verdict::Kind kind) {
    const Away away = *std::exchange(away_, std::nullopt);
    if (kind == Verdict::Kind::Cleared)
        say(LimitsCall::Kind::Cleared, away.giveBack ? "Position handed back" : "Advantage given back",
            "No further action");
    else
        say(LimitsCall::Kind::NoAdvantage, "Track limits", "No advantage · no action");
    return {kind, away.lap};
}

TrackLimits::Verdict TrackLimits::big(double cost, double shorter, std::optional<double> gained) {
    const int lap = std::exchange(away_, std::nullopt)->lap;
    strikes_++;
    penalty_ += cost;
    std::string detail = "Track limits · major cut";
    if (gained && *gained >= 0.5)
        detail = "Track limits · " + seconds(*gained) + " s gained";
    else if (shorter >= kShorter)
        detail = "Track limits · " + js::toFixed(js::round(shorter), 0) + " m cut";
    say(LimitsCall::Kind::Penalty, "+" + seconds(cost) + "s time penalty", std::move(detail));
    return {Verdict::Kind::Penalty, lap};
}

TrackLimits::Verdict TrackLimits::strike(Reason reason) {
    const Away away = *std::exchange(away_, std::nullopt);
    return charge(reason, away.lap, away.points, away.places);
}

TrackLimits::Verdict TrackLimits::charge(Reason reason, int lap, double points, int places) {
    constexpr std::array kWhy{"Illegal overtake · position not returned", "Corner cut", "Did not lift",
                              "Touched a barrier · lap deleted", "Time gained"};
    // Within a sentence
    constexpr std::array kWhyInside{"illegal overtake · position not returned", "corner cut", "did not lift",
                                    "touched a barrier", "time gained"};
    using Kind = LimitsCall::Kind;
    const std::string why = kWhy[static_cast<std::size_t>(reason)];
    strikes_++;
    if (reason == Reason::Overtook) {
        const bool dear = places > 1 && !classic();
        const double cost = dear ? kPlacesPenalty : kPlacePenalty;
        penalty_ += cost;
        say(Kind::Penalty, "+" + seconds(cost) + "s time penalty", why);
        return {Verdict::Kind::Penalty, lap};
    }
    if (classic()) {
        points_ += 1.0;
        if (points_ < rules_->allowed) {
            say(Kind::Warning,
                "Track limits · warning " + js::toFixed(points_, 0) + "/" + std::to_string(rules_->allowed),
                why);
            return {Verdict::Kind::Warning, lap};
        }
        const double cost = steps_++ == 0 ? kClassicFirst : kClassicNext;
        points_ = 0.0;
        penalty_ += cost;
        say(Kind::Penalty, "+" + seconds(cost) + "s time penalty",
            std::string("Track limits · ") + kWhyInside[static_cast<std::size_t>(reason)]);
        return {Verdict::Kind::Penalty, lap};
    }
    const bool whole = rules_->scoring == LimitsRules::Scoring::Strikes;
    points_ = js::round((points_ + (whole ? 1.0 : js::max(0.25, points))) * 4.0) / 4.0;
    const auto next = [this] { return static_cast<double>((steps_ + 1) * rules_->allowed); };
    int cost = 0;
    while (steps_ < 3 && points_ >= next()) {
        if (static_cast<std::size_t>(steps_) < kPenalties.size())
            cost += kPenalties[static_cast<std::size_t>(steps_)];
        steps_++;
    }
    penalty_ += cost;
    const std::string count = !whole           ? js::toFixed(points_, 2) + " pts"
                              : points_ == 1.0 ? "1 strike"
                                               : js::toFixed(points_, 0) + " strikes";
    if (steps_ >= 3) {
        disqualified_ = true;
        say(Kind::Disqualified, "Disqualified · track limits", count);
        return {Verdict::Kind::Disqualified, lap};
    }
    if (cost > 0) {
        say(Kind::Penalty, "+" + seconds(cost) + "s time penalty", "Track limits · " + count);
        return {Verdict::Kind::Penalty, lap};
    }
    if (points_ >= next() - 1.0 && warned_ != steps_) {
        warned_ = steps_;
        const auto step = static_cast<std::size_t>(steps_);
        say(Kind::FinalWarning, "Black and white flag",
            why + " · next is " +
                (step < kPenalties.size() ? "+" + std::to_string(kPenalties[step]) + " s"
                                          : std::string("disqualification")));
    } else {
        say(Kind::Warning, "Track limits · warning", why + " · " + count);
    }
    return {Verdict::Kind::Warning, lap};
}

LimitsReading TrackLimits::reading() const {
    using Scoring = LimitsRules::Scoring;
    LimitsReading out{.strikes = strikes_, .penalty = penalty_};
    if (!rules_) {
        out.of = kStrikesShown;
    } else if (rules_->scoring != Scoring::Off) {
        out.of = rules_->allowed;
        out.quarters = rules_->scoring == Scoring::Points;
        out.points = classic() ? points_
                               : clamp(points_ - std::min(steps_, 2) * rules_->allowed, 0.0, rules_->allowed);
    }
    if (away_ && judged_ && away_->off >= kTouch) {
        const Away& away = *away_;
        LimitsReading::Pending& pending = out.pending.emplace(
            LimitsReading::Pending{.stage = away.stage, .gained = away.gained, .place = away.giveBack});
        if (away.stage == Stage::GiveBack) {
            const double placeBack = classic() ? kClassicPlaceBack : kPlaceBack;
            // The time for a place runs once the car has kept it for a moment
            pending.left = clamp(away.left, 0.0, placeBack);
            const double share = away.giveBack ? away.left / placeBack
                                 : away.until  ? away.done
                                               : away.done / js::max(1e-3, away.owes);
            pending.progress = clamp(share, 0.0, 1.0);
        }
    }
    if (call_ && now_ * 1000.0 - calledAt_ * 1000.0 < kSays)
        out.call = call_;
    return out;
}

} // namespace lcd
