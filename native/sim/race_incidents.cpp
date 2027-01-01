#include "sim/race_incidents.hpp"

#include "core/jsmath.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <ranges>

namespace lcd {

namespace {

/// How far off its consequences are looked at (s)
constexpr double kLooksAfter = 3.0;
/// The same two again within this are one incident (s)
constexpr double kSamePair = 4.0;
/// Touches slower than this are let go, and only those faster than that are spoken of (m/s)
constexpr double kLeast = 1.5;
constexpr double kSpokenOf = 3.0;
/// So much broken is a consequence
constexpr double kHurt = 0.15;
constexpr double kPenalty = 5.0;
constexpr double kPenaltyOut = 10.0;
/// For so long the guilty driver takes care, or half as long after a warning (s), and so much
constexpr double kTakesCare = 20.0;
constexpr double kCare = 0.35;
/// A call is shown for so long (s)
constexpr double kShown = 6.0;
/// The web keeps no more
constexpr std::size_t kMostCalls = 40;

} // namespace

Incident contactIncident(const CarTouch& touch) {
    // The one behind first
    const bool inOrder = touch.first.ahead >= 0.0;
    const std::size_t a = inOrder ? 0 : 1;
    const std::size_t b = 1 - a;
    return {.kind = Incident::Kind::Contact,
            .car = touch.cars[a],
            .other = touch.cars[b],
            .speed = touch.speed,
            .ahead = std::abs(touch.first.ahead),
            .lateral = {touch.first.lateral[a], touch.first.lateral[b]},
            .across = {touch.first.across[a], touch.first.across[b]}};
}

ContactBlame blameFor(const Incident& it) {
    constexpr double kLength = 5.0;
    constexpr double kWidth = 1.95;
    // Slower than this, two cars side by side only wobble (m/s)
    constexpr double kMoves = 0.7;
    const double apart = it.lateral[1] - it.lateral[0];
    if (std::abs(apart) < 0.65 * kWidth && it.ahead > 0.55 * kLength)
        return {0, RaceFault::HitAhead};
    const double side = apart < 0.0 ? -1.0 : 1.0;
    const std::array<double, 2> towards{it.across[0] * side, -it.across[1] * side};
    if (towards[0] + towards[1] > kMoves)
        for (const int i : {0, 1}) {
            const auto at = static_cast<std::size_t>(i);
            if (towards[at] > kMoves && towards[at] > 2.0 * js::max(0.0, towards[1 - at]))
                return {i, RaceFault::MovedAcross};
        }
    return {};
}

void RaceIncidents::start(std::size_t cars, std::optional<std::size_t> player) {
    const std::uint64_t said = said_;
    *this = {};
    said_ = said;
    player_ = player;
    penalties_.assign(cars, 0.0);
    careful_.assign(cars, -std::numeric_limits<double>::infinity());
}

void RaceIncidents::say(RaceCall call) {
    call.id = ++said_;
    calls_.push_back(call);
    if (calls_.size() > kMostCalls)
        calls_.erase(calls_.begin());
}

void RaceIncidents::judge(double now, std::span<const Incident> happened) {
    using Kind = Incident::Kind;
    for (const Incident& it : happened) {
        if (it.kind == Kind::Contact) {
            contact(it, now);
            continue;
        }
        for (Inquiry& of : open_) {
            if (!of.guilty || of.victim != it.car)
                continue;
            if (it.kind == Kind::Damage)
                of.damage = js::max(of.damage, it.severity);
            of.spun = of.spun || it.kind == Kind::Spin;
            of.out = of.out || it.kind == Kind::Out;
        }
        if (it.kind == Kind::Out)
            say({.kind = RaceCall::Kind::Out,
                 .car = it.car,
                 .why = isPlayer(it.car) ? RaceFault::Damage : RaceFault::None,
                 .at = now});
    }
    // The newest first
    for (std::size_t i = open_.size(); i-- > 0;) {
        if (now - open_[i].since < kLooksAfter && !open_[i].out)
            continue;
        const Inquiry done = open_[i];
        open_.erase(open_.begin() + static_cast<std::ptrdiff_t>(i));
        decide(done, now);
    }
}

void RaceIncidents::contact(const Incident& it, double now) {
    if (it.speed < kLeast)
        return;
    const std::pair pair = std::minmax(it.car, it.other);
    const auto [before, first] = met_.try_emplace(pair, now);
    if (!first && now - std::exchange(before->second, now) < kSamePair) {
        const auto same = std::ranges::find_if(
            open_, [&](const Inquiry& of) { return std::pair(std::minmax(of.cars[0], of.cars[1])) == pair; });
        if (same != open_.end())
            same->speed = js::max(same->speed, it.speed);
        return;
    }
    const ContactBlame blame = blameFor(it);
    Inquiry& of = open_.emplace_back();
    of.cars = {it.car, it.other};
    of.why = blame.why;
    of.since = now;
    of.lap = playerLap;
    of.speed = it.speed;
    if (blame.side) {
        of.guilty = *blame.side == 0 ? it.car : it.other;
        of.victim = *blame.side == 0 ? it.other : it.car;
    }
    if ((isPlayer(it.car) || isPlayer(it.other)) && it.speed > kSpokenOf)
        say({.kind = RaceCall::Kind::Investigation,
             .car = *player_,
             .other = isPlayer(it.car) ? it.other : it.car,
             .at = now});
}

void RaceIncidents::decide(const Inquiry& it, double now) {
    if (!it.guilty) {
        if ((isPlayer(it.cars[0]) || isPlayer(it.cars[1])) && it.speed > kSpokenOf)
            say({.kind = RaceCall::Kind::NoAction, .car = *player_, .at = now});
        return;
    }
    const bool consequence = it.spun || it.out || it.damage >= kHurt;
    if (!isPlayer(*it.guilty))
        careful_[*it.guilty] = now + (consequence ? kTakesCare : kTakesCare / 2.0);
    if (consequence) {
        const double cost = it.out ? kPenaltyOut : kPenalty;
        penalties_[*it.guilty] += cost;
        if (isPlayer(*it.guilty))
            playerCalls_.push_back({it.lap, RaceFault::Collision});
        say({.kind = RaceCall::Kind::Penalty,
             .car = *it.guilty,
             .other = it.victim,
             .why = RaceFault::Collision,
             .seconds = cost,
             .at = now});
    } else if ((isPlayer(*it.guilty) || isPlayer(it.victim)) && it.speed > kSpokenOf) {
        if (isPlayer(*it.guilty))
            playerCalls_.push_back({it.lap, it.why, true});
        say({.kind = RaceCall::Kind::Warning,
             .car = *it.guilty,
             .other = it.victim,
             .why = it.why,
             .at = now});
    }
}

void RaceIncidents::penalise(double now, std::size_t car, double seconds, RaceFault why, double limit) {
    call(now,
         {.kind = RaceCall::Kind::Penalty, .car = car, .why = why, .seconds = seconds, .limit = limit});
}

void RaceIncidents::call(double now, RaceCall call) {
    if (call.kind == RaceCall::Kind::Penalty) {
        penalties_[call.car] += call.seconds;
        if (isPlayer(call.car))
            playerCalls_.push_back({playerLap, call.why});
    }
    call.at = now;
    say(call);
}

void RaceIncidents::show(double now, Yellow flag) {
    // A zone's edge or two incidents after each other flicker: it has to be out for so long, and to be over
    // for so long, to be called. One that was only passed by ends without a word (s)
    constexpr double kOut = 0.35;
    constexpr double kOver = 1.0;
    constexpr double kWorthClearing = 2.0;
    /// Longer than this isn't a step (s)
    constexpr double kStep = 0.25;
    using Kind = RaceCall::Kind;
    const double step = lookedAt_ ? now - *lookedAt_ : kStep;
    lookedAt_ = now;
    if (!player_)
        return;
    if (flag > shown_) {
        if (shown_ == Yellow::None && step > 0.0 && step < kStep) {
            newFor_ += step;
            if (newFor_ < kOut)
                return;
        }
        newFor_ = 0.0;
        call(now, {.kind = Kind::Flag,
                   .car = *player_,
                   .flag = flag == Yellow::Double ? RaceCall::Flag::DoubleYellow : RaceCall::Flag::Yellow});
        if (shown_ == Yellow::None)
            shownAt_ = now;
        overAt_.reset();
        shown_ = flag;
        return;
    }
    newFor_ = 0.0;
    if (flag != Yellow::None) {
        overAt_.reset();
        shown_ = flag;
        return;
    }
    if (shown_ == Yellow::None)
        return;
    if (!overAt_)
        overAt_ = now;
    if (now - *overAt_ < kOver)
        return;
    if (*overAt_ - shownAt_ >= kWorthClearing)
        call(now, {.kind = Kind::Green, .car = *player_});
    shown_ = Yellow::None;
    overAt_.reset();
}

void RaceIncidents::disqualify(double now) {
    if (player_)
        say({.kind = RaceCall::Kind::Penalty, .car = *player_, .why = RaceFault::TrackLimits, .at = now});
}

double RaceIncidents::caution(std::size_t car, double now) const {
    return now < careful_[car] ? kCare : 0.0;
}

std::vector<RaceCall> RaceIncidents::calls(double now) const {
    std::vector<RaceCall> out;
    for (const RaceCall& call : calls_ | std::views::reverse)
        if (now - call.at < kShown)
            out.push_back(call);
    return out;
}

} // namespace lcd
