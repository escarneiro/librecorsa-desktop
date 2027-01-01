#include "net/steward/steward.hpp"

#include "core/jsmath.hpp"
#include "net/steward/contact_judge.hpp"
#include "sim/lap_ring.hpp"
#include "sim/online_contact.hpp"

#include <algorithm>
#include <cmath>

namespace lcd::net {

namespace {

// What became of a touch is looked at for so long, and word of it may come so late (ms)
constexpr double kAftermath = 3000.0;
constexpr double kLateWord = 600.0;
/// Touches of the same two so soon after each other are one (ms)
constexpr double kSameTouch = 4000.0;
/// A gentler one is let go (m/s)
constexpr double kMatters = 3.0;
/// No moderation as everybody starts (s)
constexpr double kStartFor = 20.0;
constexpr double kKmh = 3.6;

std::pair<std::size_t, std::size_t> pairOf(std::size_t a, std::size_t b) {
    return std::minmax(a, b);
}

} // namespace

Steward::Steward(std::string race, std::span<const std::string> grid, const Rules& rules)
    : race_(std::move(race)), rules_(rules) {
    for (const std::string& peer : grid)
        cars_.emplace_back().peer = peer;
}

std::optional<std::size_t> Steward::find(std::string_view peer) const {
    const auto it = std::ranges::find(cars_, peer, &Car::peer);
    return it != cars_.end() ? std::optional(static_cast<std::size_t>(it - cars_.begin())) : std::nullopt;
}

double Steward::raceTime(double at) const {
    return js::round((at - rules_.startsAt) / 100.0) / 10.0;
}

// ---- What it hears ----

void Steward::hear(std::string_view peer, const CarPacket& packet, double arrival) {
    const auto car = find(peer);
    if (!car)
        return;
    if (const CarMoment* const moment = cars_[*car].history.take(packet, arrival, race_))
        braking_.note(*car, *moment);
}

bool Steward::onOpeningLap(const Car& car, double at) const {
    const auto then = car.history.at(at, 1000.0);
    return !then || !then->distance || inOpeningTruce(*then->distance, rules_.lap);
}

void Steward::report(std::string_view from, std::string_view other, double at, double closing, double now) {
    constexpr double kTooOld = 5000.0;
    constexpr double kAhead = 1000.0;
    auto a = find(from);
    auto b = find(other);
    if (rules_.noTouches || !a || !b || a == b)
        return;
    if (isExempt(cars_[*a])) {
        if (isExempt(cars_[*b]))
            return;
        std::swap(a, b);
    }
    for (const std::size_t i : {*a, *b})
        if (cars_[i].isOut() || cars_[i].finished)
            return;
    if (at < rules_.startsAt || at > now + kAhead || now - at > kTooOld)
        return;
    if (rules_.openingTruce && (onOpeningLap(cars_[*a], at) || onOpeningLap(cars_[*b], at)))
        return;
    const Pair pair = pairOf(*a, *b);
    for (Touch& touch : open_)
        if (pairOf(touch.car, touch.other) == pair && std::abs(touch.at - at) < kSameTouch) {
            touch.closing = js::max(touch.closing, closing);
            return;
        }
    if (const auto before = decided_.find(pair);
        before != decided_.end() && std::abs(at - before->second) < kSameTouch)
        return;
    open_.push_back({.car = *a, .other = *b, .at = at, .closing = closing});
    if (closing >= kMatters)
        waiting_.push_back({.number = ++calls_,
                            .kind = CallKind::Investigation,
                            .reason = CallReason::Contact,
                            .peer = cars_[*a].peer,
                            .at = raceTime(at),
                            .other = cars_[*b].peer});
}

void Steward::left(std::string_view peer, double now) {
    if (const auto car = find(peer); car && !cars_[*car].goneAt)
        cars_[*car].goneAt = now;
}

void Steward::back(std::string_view peer) {
    if (const auto car = find(peer))
        cars_[*car].goneAt.reset();
}

void Steward::finished(std::string_view peer) {
    if (const auto car = find(peer))
        cars_[*car].finished = true;
}

// ---- What it makes of it ----

std::vector<Call> Steward::tick(double now) {
    // On every car's words of a moment ago, which have all come by now (ms)
    constexpr double kBlueEvery = 250.0;
    constexpr double kBlueLag = 250.0;
    /// A computer that slept doesn't judge all that it missed (s)
    constexpr double kCatchesUp = 3.0;
    now_ = js::max(now_, now);
    std::vector<Call> out = std::exchange(waiting_, {});
    for (std::size_t i = 0; i < open_.size();) {
        const Touch touch = open_[i];
        if (now < touch.at + kAftermath + kLateWord) {
            i++;
            continue;
        }
        open_.erase(open_.begin() + static_cast<std::ptrdiff_t>(i));
        decide(touch, out);
    }
    const double second = std::floor((now - rules_.startsAt) / 1000.0);
    if (second > second_) {
        second_ = js::max(second_ + 1.0, second - kCatchesUp);
        countSecond(now, out);
    }
    if (now - blueAt_ >= kBlueEvery) {
        blueAt_ = now;
        judgeBlue(now - kBlueLag, out);
    }
    return out;
}

void Steward::give(Car& car, Call call, double at, std::vector<Call>& out) {
    using Kind = CallKind;
    if (call.kind == Kind::TimePenalty &&
        (call.reason == CallReason::Collision || call.reason == CallReason::Punt))
        car.collisions++;
    if (call.kind == Kind::Warning && call.reason == CallReason::Contact)
        car.warnings++;
    if (call.kind == Kind::Warning && call.reason == CallReason::Weaving)
        car.weaves++;
    car.penalty += call.seconds.value_or(0.0);
    car.disqualified = car.disqualified || call.kind == Kind::Disqualified;
    car.removed = car.removed || call.kind == Kind::Removed;
    if (call.ghostFor) {
        // From now on, not from the touch some seconds ago
        car.ghostUntil = js::max(car.ghostUntil, js::max(at, now_) + *call.ghostFor * 1000.0);
        call.ghostUntil = raceTime(car.ghostUntil);
    }
    call.number = ++calls_;
    call.peer = car.peer;
    call.at = raceTime(at);
    out.push_back(std::move(call));
}

void Steward::decide(const Touch& touch, std::vector<Call>& out) {
    constexpr double kPenalty = 5.0;
    constexpr double kPenaltyOut = 10.0;
    constexpr double kGhostFor = 5.0;
    /// From this penalty on for the rest of the race, and with this one it is over
    constexpr int kGhostFrom = 2;
    constexpr int kEndsAt = 3;
    constexpr int kWarningsEach = 3;
    decided_[pairOf(touch.car, touch.other)] = touch.at;
    ContactVerdict verdict =
        judgeTouch(cars_[touch.car].history, cars_[touch.other].history, touch.at, touch.closing);
    if (!verdict.confirmed)
        return;
    const std::size_t behind = verdict.turned ? touch.other : touch.car;
    const std::size_t before = verdict.turned ? touch.car : touch.other;
    if (verdict.guilty == 0 && verdict.why == RaceFault::HitAhead &&
        braking_.isUnexpected(before, cars_[before].history, touch.at)) {
        verdict.guilty.reset();
        verdict.punt = false;
    }
    if (!verdict.guilty) {
        if (verdict.closing >= kMatters && !isExempt(cars_[behind]))
            give(cars_[behind],
                 {.kind = CallKind::NoAction, .reason = CallReason::Contact, .other = cars_[before].peer},
                 touch.at, out);
        return;
    }
    Car& guilty = cars_[*verdict.guilty == 0 ? behind : before];
    const Car& victim = cars_[*verdict.guilty == 0 ? before : behind];
    if (isExempt(guilty))
        return;
    const Aftermath after = aftermathOf(victim.history, touch.at, kAftermath);
    const bool gone =
        victim.goneAt && *victim.goneAt >= touch.at && *victim.goneAt <= touch.at + kAftermath + kLateWord;
    const bool hurt = after.spun || after.slowed || after.off || gone;
    const auto call = [&](Call it) {
        it.other = victim.peer;
        give(guilty, std::move(it), touch.at, out);
    };
    if (hurt || verdict.punt) {
        const int count = guilty.collisions + 1;
        call({.kind = CallKind::TimePenalty,
              .reason = hurt ? CallReason::Collision : CallReason::Punt,
              .seconds = gone ? kPenaltyOut : kPenalty,
              .ghostFor = count >= kGhostFrom ? kGhostForGood : kGhostFor});
        if (count >= kEndsAt)
            call({.kind = CallKind::Disqualified, .reason = CallReason::IncidentLimit});
    } else if (verdict.closing >= kMatters) {
        const int count = guilty.warnings + 1;
        call({.kind = CallKind::Warning, .reason = CallReason::Contact});
        if (count % kWarningsEach == 0)
            call({.kind = CallKind::TimePenalty, .reason = CallReason::Contact, .seconds = kPenalty});
    }
}

void Steward::judgeBlue(double at, std::vector<Call>& out) {
    constexpr double kNear = 400.0;
    if (at < rules_.startsAt)
        return;
    struct Seen {
        std::size_t car = 0;
        CarMoment moment;
    };
    std::vector<Seen> seen;
    for (std::size_t i = 0; i < cars_.size(); i++)
        if (!cars_[i].goneAt && !cars_[i].isOut())
            if (const auto moment = cars_[i].history.at(at, kNear); moment && moment->distance)
                seen.push_back({i, *moment});
    const double seconds = blueFrom_ ? js::max(0.0, js::min(1.0, (at - *blueFrom_) / 1000.0)) : 0.0;
    blueFrom_ = at;
    // All are judged before the first call changes anything
    struct Ignored {
        std::size_t car = 0;
        BlueFlags::Call call;
    };
    std::vector<Ignored> ignored;
    for (const Seen& me : seen) {
        Car& car = cars_[me.car];
        if (isExempt(car))
            continue;
        if (me.moment.inPits || car.finished) {
            car.blue.clear();
            continue;
        }
        std::vector<BlueFlags::Lapper> lappers;
        for (const Seen& it : seen)
            if (it.car != me.car && !it.moment.inPits && !it.moment.offTrack && !it.moment.hazard &&
                !cars_[it.car].finished && *it.moment.distance - *me.moment.distance >= 0.5 * rules_.lap)
                lappers.push_back({.car = it.car,
                                   .behind = wrap(*me.moment.distance - *it.moment.distance, rules_.lap),
                                   .speed = js::max(0.0, it.moment.speed)});
        for (const BlueFlags::Call& call : car.blue.update(seconds, lappers))
            ignored.push_back({me.car, call});
    }
    for (const auto& [car, call] : ignored) {
        Call it{.kind = CallKind::Warning, .reason = CallReason::BlueFlag, .other = cars_[call.car].peer};
        if (call.seconds > 0.0) {
            it.kind = CallKind::TimePenalty;
            it.seconds = call.seconds;
        }
        give(cars_[car], std::move(it), at, out);
    }
}

void Steward::countSecond(double now, std::vector<Call>& out) {
    /// Of one that says nothing nobody knows what it does (ms)
    constexpr double kSilent = 1500.0;
    if (second_ < kStartFor)
        return;
    std::vector<std::size_t> live;
    for (std::size_t i = 0; i < cars_.size(); i++) {
        const CarMoment* const last = cars_[i].history.latest();
        if (last != nullptr && !cars_[i].goneAt && !cars_[i].finished && !cars_[i].isOut() &&
            now - last->at <= kSilent)
            live.push_back(i);
    }
    judgeWeaving(live, now, out);
    for (const std::size_t i : live)
        if (!isExempt(cars_[i]))
            moderate(cars_[i], out);
}

void Steward::judgeWeaving(std::span<const std::size_t> live, double now, std::vector<Call>& out) {
    constexpr double kClose = 30.0;
    /// The same two are left alone for so long after it (ms)
    constexpr double kAgain = 10'000.0;
    constexpr double kPenalty = 5.0;
    for (const std::size_t i : live) {
        Car& front = cars_[i];
        const CarMoment& a = *front.history.latest();
        if (!a.distance || a.inPits || isExempt(front))
            continue;
        for (const std::size_t j : live) {
            const CarMoment& b = *cars_[j].history.latest();
            if (i == j || !b.distance || b.inPits)
                continue;
            const double gap = *a.distance - *b.distance;
            if (gap <= 0.0 || gap > kClose)
                continue;
            const auto before = weaved_.find({i, j});
            if (before != weaved_.end() && now - before->second < kAgain)
                continue;
            if (!weaves(front.history, cars_[j].history, a.at))
                continue;
            weaved_[{i, j}] = now;
            give(front, {.kind = CallKind::Warning, .reason = CallReason::Weaving, .other = cars_[j].peer},
                 a.at, out);
            if (front.weaves % 2 == 0)
                give(front,
                     {.kind = CallKind::TimePenalty,
                      .reason = CallReason::Weaving,
                      .other = cars_[j].peer,
                      .seconds = kPenalty},
                     a.at, out);
        }
    }
}

void Steward::moderate(Car& car, std::vector<Call>& out) {
    /// Farther back than this in a second (m), and faster (m/s), is the wrong way
    constexpr double kBack = 2.0;
    constexpr double kDrives = 20.0 / kKmh;
    constexpr double kStands = 5.0 / kKmh;
    const CarMoment& now = *car.history.latest();
    const auto before = car.history.at(now.at - 1000.0, 400.0);
    const bool onRoad = !now.inPits && !now.offTrack;
    const bool back =
        before && now.distance && before->distance && *now.distance - *before->distance < -kBack;
    const bool wrongWay = onRoad && back && now.speed > kDrives;
    const bool blocks = onRoad && now.speed < kStands && (!before || before->speed < kStands);
    const double at = now.at;
    for (const RoadModeration::Action& action : car.moderation.update(wrongWay, blocks)) {
        Call call{.kind = action.kind, .reason = action.reason};
        if (action.kind == CallKind::Warning) {
            call.next = action.next;
            call.nextIn = action.in;
        }
        give(car, std::move(call), at, out);
    }
}

// ---- Of a car ----

double Steward::penalty(std::string_view peer) const {
    const auto car = find(peer);
    return car ? cars_[*car].penalty : 0.0;
}

bool Steward::isDisqualified(std::string_view peer) const {
    const auto car = find(peer);
    return car && cars_[*car].disqualified;
}

bool Steward::isRemoved(std::string_view peer) const {
    const auto car = find(peer);
    return car && cars_[*car].removed;
}

} // namespace lcd::net
