#include "net/steward/race_calls.hpp"

#include "core/jsmath.hpp"
#include "net/steward/pit_judges.hpp"
#include "net/steward/steward.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace lcd::net {

namespace {

/// Above those that this player says to itself
constexpr std::uint64_t kFirstId = 2'000'000;

bool isPenalty(const Call& call) {
    return call.kind == CallKind::TimePenalty || call.kind == CallKind::DriveThrough ||
           call.kind == CallKind::StopGo;
}
bool isServed(const Call& call) {
    return call.kind == CallKind::DriveThrough || call.kind == CallKind::StopGo;
}
bool endsIt(const Call& call) {
    return call.kind == CallKind::Disqualified || call.kind == CallKind::Removed;
}

RaceFault faultOf(CallReason reason) {
    switch (reason) {
    case CallReason::Collision:
        return RaceFault::Collision;
    case CallReason::Punt:
        return RaceFault::Punt;
    case CallReason::Contact:
        return RaceFault::Contact;
    case CallReason::WrongWay:
        return RaceFault::WrongWay;
    case CallReason::Blocking:
        return RaceFault::Blocking;
    case CallReason::Weaving:
        return RaceFault::Weaving;
    case CallReason::IncidentLimit:
        return RaceFault::IncidentLimit;
    case CallReason::BlueFlag:
        return RaceFault::BlueFlag;
    case CallReason::RaceDirector:
        return RaceFault::Director;
    case CallReason::FullCourseYellow:
        return RaceFault::YellowSpeeding;
    case CallReason::VirtualSafetyCar:
        return RaceFault::TooFast;
    case CallReason::RedFlag:
        return RaceFault::RedSpeeding;
    case CallReason::NeutralPass:
        return RaceFault::NeutralPass;
    case CallReason::Unserved:
        return RaceFault::Unserved;
    case CallReason::MandatoryStop:
        return RaceFault::MissedStops;
    case CallReason::BrakeTest:
        break;
    }
    return RaceFault::None;
}

/// None for what isn't told to this player
std::optional<RaceCall::Kind> kindOf(const Call& call, bool mine, bool seesAll) {
    using Kind = RaceCall::Kind;
    switch (call.kind) {
    case CallKind::Investigation:
        return Kind::Investigation;
    case CallKind::NoAction:
        return Kind::NoAction;
    case CallKind::Warning:
        // Of a contact both are told
        return mine || seesAll || call.reason == CallReason::Contact ? std::optional(Kind::Warning)
                                                                     : std::nullopt;
    case CallKind::TimePenalty:
        return Kind::Penalty;
    case CallKind::Disqualified:
        return Kind::Disqualified;
    case CallKind::ToPits:
        return mine || seesAll ? std::optional(Kind::ToPits) : std::nullopt;
    case CallKind::Removed:
        return Kind::Removed;
    case CallKind::DriveThrough:
        return Kind::DriveThrough;
    case CallKind::StopGo:
        return Kind::StopGo;
    case CallKind::Served:
        return Kind::Served;
    case CallKind::Cleared:
        return Kind::Rescinded;
    case CallKind::Message:
        return call.text && !call.text->empty() ? std::optional(Kind::Message) : std::nullopt;
    case CallKind::Ghost:
        return mine ? std::optional(Kind::Ghosted) : std::nullopt;
    }
    return std::nullopt;
}

} // namespace

bool RaceCalls::take(const Call& call, double now, int laps, bool replay) {
    constexpr std::size_t kMostTold = 20;
    if (!calls_.emplace(call.number, call).second)
        return false;
    if (call.ghostFor && *call.ghostFor > 0.0) {
        const double until = call.ghostUntil.value_or(now + *call.ghostFor);
        const auto it = ghostUntil_.try_emplace(call.peer, until).first;
        it->second = js::max(it->second, until);
    }
    if (endsIt(call))
        out_.insert(call.peer);
    if (call.kind == CallKind::Disqualified)
        disqualified_.insert(call.peer);
    const bool mine = call.peer == own_;
    if (mine) {
        if (call.kind == CallKind::ToPits && !replay)
            toPits_ = true;
        if (isServed(call)) {
            mine_[call.number] = {.kind = call.kind,
                                  .seconds = call.seconds.value_or(0.0),
                                  .before = laps + call.withinLaps.value_or(kLapsToServe)};
        } else if (call.kind == CallKind::Disqualified ||
                   ((call.kind == CallKind::Served || call.kind == CallKind::Cleared) && !call.settles)) {
            mine_.clear();
        } else if (call.settles && (call.kind == CallKind::Served || call.kind == CallKind::Cleared ||
                                    call.reason == CallReason::Unserved)) {
            mine_.erase(*call.settles);
        }
    }
    if (seesAll_ || mine || call.other == own_ || endsIt(call) || call.toAll) {
        told_.push_back({call, now});
        if (told_.size() > kMostTold)
            told_.erase(told_.begin());
    }
    return true;
}

bool RaceCalls::isGhost(std::string_view peer, double now) const {
    if (ghosts_.contains(peer) || out_.contains(peer))
        return true;
    const auto it = ghostUntil_.find(peer);
    return it != ghostUntil_.end() && it->second > now;
}

std::vector<Call> RaceCalls::all() const {
    std::vector<Call> out;
    for (const auto& [number, call] : calls_)
        out.push_back(call);
    std::ranges::stable_sort(out, {}, &Call::at);
    return out;
}

std::set<int> RaceCalls::settled() const {
    std::set<int> out;
    for (const auto& [number, call] : calls_) {
        if (call.settles) {
            if (call.kind == CallKind::Served || call.kind == CallKind::Cleared ||
                call.reason == CallReason::Unserved)
                out.insert(*call.settles);
        } else if (call.kind == CallKind::Cleared) {
            for (const auto& [other, it] : calls_)
                if (it.peer == call.peer && it.at <= call.at && isPenalty(it))
                    out.insert(other);
        }
    }
    return out;
}

std::vector<Call> RaceCalls::open(std::string_view peer) const {
    const std::set<int> done = settled();
    std::vector<Call> out = all();
    std::erase_if(out, [&](const Call& call) {
        return call.peer != peer || done.contains(call.number) || !isPenalty(call);
    });
    return out;
}

std::vector<Call> RaceCalls::toServe() const {
    const std::set<int> done = settled();
    std::vector<Call> out = all();
    std::erase_if(out, [&](const Call& call) {
        return !isServed(call) || done.contains(call.number) || out_.contains(call.peer);
    });
    return out;
}

void RaceCalls::setBefore(const std::map<int, int>& before) {
    for (const auto& [number, laps] : before)
        if (const auto it = mine_.find(number); it != mine_.end())
            it->second.before = laps;
}

std::vector<RaceCall>
RaceCalls::told(double now,
                const std::function<std::optional<std::size_t>(const std::string&)>& numberOf) const {
    constexpr double kTold = 6.0;
    constexpr double kDirectorTold = 10.0;
    std::vector<RaceCall> out;
    for (auto it = told_.rbegin(); it != told_.rend(); ++it) {
        const Call& call = it->call;
        const bool mine = call.peer == own_;
        const double since = now - it->at;
        double lasts = call.kind == CallKind::Message || isServed(call) ? kDirectorTold : kTold;
        if (call.nextIn)
            lasts = js::max(lasts, *call.nextIn);
        // Why this player's race is over stays there
        if (mine && endsIt(call))
            lasts = std::numeric_limits<double>::infinity();
        // The clock may have been set back a little
        if (since > lasts || since < -1.0)
            continue;
        const auto kind = kindOf(call, mine, seesAll_);
        const auto car = numberOf(call.peer);
        if (!kind || (!car && !call.toAll))
            continue;
        RaceCall& said = out.emplace_back();
        said.id = kFirstId + static_cast<std::uint64_t>(call.number);
        said.kind = *kind;
        said.car = car.value_or(0);
        if (call.other)
            said.other = numberOf(*call.other);
        said.why = faultOf(call.reason);
        said.seconds = call.seconds.value_or(0.0);
        said.at = call.at;
        if (isServed(call))
            said.limit = call.withinLaps.value_or(kLapsToServe);
        else if (call.reason == CallReason::MandatoryStop)
            said.limit = js::max(1.0, js::round(call.seconds.value_or(kMissedStop) / kMissedStop));
        if (call.nextIn)
            said.within = js::max(0.0, std::ceil(*call.nextIn - since));
        said.outNext = call.next == CallKind::Removed;
        said.ghostForGood = call.ghostFor.value_or(0.0) >= kGhostForGood;
        if (call.kind == CallKind::Ghost)
            said.seconds = call.ghostFor.value_or(0.0);
        said.otherIsPlayer = call.other == own_;
        said.toAll = call.toAll;
        said.text = call.text.value_or("");
    }
    return out;
}

} // namespace lcd::net
