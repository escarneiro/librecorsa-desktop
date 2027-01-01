#include "net/steward/race_control.hpp"

#include "core/jsmath.hpp"

#include <algorithm>
#include <array>

namespace lcd::net {

namespace {

/// The director's calls are counted from here on, the steward's from 1
constexpr int kDirectorsFrom = 100'000;

} // namespace

int requiredStops(int rule, int laps, bool hasPitLane) {
    constexpr int kMost = 2;
    return hasPitLane ? std::max(0, std::min({rule, kMost, laps - 2})) : 0;
}

RaceControl::RaceControl(const RaceStart& start, const Rules& rules)
    : grid_(start.grid.begin(), start.grid.end()), penalties_(rules.penalties), present_(grid_),
      stops_(rules.stops) {
    if (rules.steward)
        steward_.emplace(start.id, start.grid, *rules.steward);
}

Call& RaceControl::next(std::vector<Call>& out, CallKind kind, CallReason reason, const std::string& peer,
                        double at) {
    return out.emplace_back(
        Call{.number = kDirectorsFrom + ++count_, .kind = kind, .reason = reason, .peer = peer, .at = at});
}

void RaceControl::setPresent(const std::set<std::string, std::less<>>& present, double now) {
    if (!steward_)
        return;
    for (const std::string& peer : present_)
        if (!present.contains(peer))
            steward_->left(peer, now);
    for (const std::string& peer : present)
        if (!present_.contains(peer))
            steward_->back(peer);
    present_ = present;
}

void RaceControl::finished(const std::string& peer) {
    if (steward_)
        steward_->finished(peer);
}

void RaceControl::placeInPits(const std::string& peer) {
    serving_.placeInPits(peer);
    stops_.placeInPits(peer);
}

std::vector<Call> RaceControl::judge(double now) {
    std::vector<Call> out;
    if (steward_)
        out = steward_->tick(now);
    for (const Call& call : out)
        if (call.kind == CallKind::ToPits)
            placeInPits(call.peer);
    return out;
}

std::vector<Call> RaceControl::watchPits(double at, double seconds, std::span<const CarInRace> cars) {
    std::vector<Call> out;
    for (const PenaltyServing::Event& event : serving_.update(cars, seconds)) {
        using Kind = PenaltyServing::Event::Kind;
        if (event.kind == Kind::Served) {
            next(out, CallKind::Served, CallReason::RaceDirector, event.peer, at).settles = event.number;
            stops_.servesPenalty(event.peer);
        } else if (event.kind == Kind::Missed) {
            next(out, CallKind::Disqualified, CallReason::Unserved, event.peer, at).settles = event.number;
            disqualified_.insert(event.peer);
        } else {
            Call& call = next(out, CallKind::TimePenalty, CallReason::Unserved, event.peer, at);
            call.settles = event.number;
            call.seconds = event.seconds;
            time_[call.number] = {event.peer, event.seconds};
        }
    }
    for (const RequiredStops::Missed& missed : stops_.update(cars, seconds)) {
        Call& call = next(out, penalties_ ? CallKind::TimePenalty : CallKind::Warning,
                          CallReason::MandatoryStop, missed.peer, at);
        if (!penalties_)
            continue;
        call.seconds = missed.stops * kMissedStop;
        time_[call.number] = {missed.peer, *call.seconds};
    }
    return out;
}

std::optional<Call> RaceControl::order(const std::string& peer, const DirectorOrder& order, double at,
                                       int laps, const RaceCalls& calls, bool home) {
    constexpr int kMostSeconds = 300;
    constexpr int kLongestStop = 60;
    const bool toAll = order.kind == CallKind::Message && order.toAll;
    if (!toAll && !grid_.contains(peer))
        return std::nullopt;
    std::vector<Call> out;
    switch (order.kind) {
    case CallKind::TimePenalty: {
        const int seconds = std::clamp(order.seconds, 0, kMostSeconds);
        if (seconds == 0)
            return std::nullopt;
        Call& call = next(out, order.kind, CallReason::RaceDirector, peer, at);
        call.seconds = seconds;
        time_[call.number] = {peer, seconds};
        break;
    }
    case CallKind::DriveThrough:
    case CallKind::StopGo: {
        if (disqualified_.contains(peer) || home)
            return std::nullopt;
        Call& call = next(out, order.kind, CallReason::RaceDirector, peer, at);
        if (order.kind == CallKind::StopGo)
            call.seconds = std::clamp(order.seconds, 1, kLongestStop);
        call.withinLaps = kLapsToServe;
        serving_.give(peer, call.number, order.kind, call.seconds.value_or(0.0), laps);
        break;
    }
    case CallKind::Cleared: {
        bool any = false;
        for (const Call& penalty : calls.open(peer)) {
            if (order.number && penalty.number != *order.number)
                continue;
            any = true;
            if (penalty.kind != CallKind::TimePenalty)
                serving_.clear(peer, penalty.number);
            else if (time_.erase(penalty.number) == 0)
                // The steward's own
                time_[penalty.number] = {peer, -penalty.seconds.value_or(0.0)};
        }
        if (!any)
            return std::nullopt;
        next(out, order.kind, CallReason::RaceDirector, peer, at).settles = order.number;
        break;
    }
    case CallKind::Message: {
        Call& call = next(out, order.kind, CallReason::RaceDirector, peer, at);
        call.text = order.text;
        call.toAll = toAll;
        break;
    }
    case CallKind::Disqualified:
        next(out, order.kind, CallReason::RaceDirector, peer, at);
        disqualified_.insert(peer);
        serving_.clear(peer);
        break;
    case CallKind::ToPits:
        placeInPits(peer);
        [[fallthrough]];
    case CallKind::Warning:
        next(out, order.kind, CallReason::RaceDirector, peer, at);
        break;
    default:
        return std::nullopt;
    }
    return out.front();
}

std::optional<Call> RaceControl::breach(const std::string& peer, int flag, std::string_view why, double at,
                                        bool home) {
    constexpr double kPenalty = 5.0;
    /// Nobody's computer gives its driver more in a race
    constexpr int kMost = 20;
    struct Breach {
        std::string_view why;
        RaceFlagKind flag;
        CallReason reason;
    };
    constexpr std::array<Breach, 5> kBreaches{
        {{"fcy", RaceFlagKind::FullCourseYellow, CallReason::FullCourseYellow},
         {"vsc", RaceFlagKind::VirtualSafetyCar, CallReason::VirtualSafetyCar},
         {"red", RaceFlagKind::Red, CallReason::RedFlag},
         {"pass", RaceFlagKind::FullCourseYellow, CallReason::NeutralPass},
         {"pass", RaceFlagKind::VirtualSafetyCar, CallReason::NeutralPass}}};
    if (!penalties_ || home || !grid_.contains(peer) || disqualified_.contains(peer))
        return std::nullopt;
    const auto shown = flags_.find(flag);
    if (shown == flags_.end())
        return std::nullopt;
    const auto it = std::ranges::find_if(
        kBreaches, [&](const Breach& one) { return one.why == why && one.flag == shown->second; });
    if (it == kBreaches.end())
        return std::nullopt;
    int& count = breaches_[peer];
    if (count >= kMost)
        return std::nullopt;
    count++;
    std::vector<Call> out;
    Call& call = next(out, CallKind::TimePenalty, it->reason, peer, at);
    call.seconds = kPenalty;
    time_[call.number] = {peer, kPenalty};
    return call;
}

std::vector<RejoinRecord::ToServe> RaceControl::leftToServe(const std::string& peer, int laps) const {
    std::vector<RejoinRecord::ToServe> out;
    for (const PenaltyServing::Penalty& penalty : serving_.of(peer))
        out.push_back({.call = penalty.number, .laps = std::max(0, penalty.before - laps)});
    return out;
}

ResultBook::Called RaceControl::called(const std::string& peer) const {
    double seconds = steward_ ? steward_->penalty(peer) : 0.0;
    for (const auto& [number, given] : time_)
        if (given.first == peer)
            seconds += given.second;
    return {.penalty = js::max(0.0, seconds),
            .disqualified = disqualified_.contains(peer) || (steward_ && steward_->isDisqualified(peer)),
            .removed = steward_ && steward_->isRemoved(peer)};
}

} // namespace lcd::net
