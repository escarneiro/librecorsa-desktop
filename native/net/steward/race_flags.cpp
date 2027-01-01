#include "net/steward/race_flags.hpp"

#include "core/jsmath.hpp"
#include "sim/flags.hpp"

#include <algorithm>
#include <cmath>

namespace lcd::net {

namespace {

/// Of the virtual safety car, as it comes out (s)
constexpr double kSpareAtFirst = 1.2;

} // namespace

FlagNow flagNow(const std::optional<RaceFlagShown>& flag, double now) {
    if (!flag)
        return {.since = now};
    if (flag->greenAt && now >= *flag->greenAt)
        return {.since = now - *flag->greenAt};
    FlagNow out{.kind = flag->kind, .since = js::max(0.0, now - flag->at)};
    if (flag->greenAt)
        out.greenIn = js::max(0.0, *flag->greenAt - now);
    if (flag->kind == RaceFlagKind::FullCourseYellow)
        out.limitKmh = flag->limitKmh.value_or(80);
    else if (flag->kind == RaceFlagKind::Red)
        out.limitKmh = kRedLimit;
    return out;
}

std::optional<RaceFlagShown> nextFlag(const std::optional<RaceFlagShown>& shown, const FlagOrder& order,
                                      const std::string& race, double now, double leaderLaps) {
    /// So that nobody is surprised by it (s)
    constexpr double kGreenAfter = 10.0;
    const std::optional<RaceFlagShown> flag = shown && shown->race == race ? shown : std::nullopt;
    const FlagNow is = flagNow(flag, now);
    if (is.kind == RaceFlagKind::Chequered)
        return std::nullopt;
    RaceFlagShown out{.race = race, .kind = order.kind, .number = (flag ? flag->number : 0) + 1, .at = now};
    const bool same = is.kind == order.kind && !is.greenIn;
    switch (order.kind) {
    case RaceFlagKind::Green:
        if (!flag || is.kind == RaceFlagKind::Green || is.greenIn)
            return std::nullopt;
        out = {.race = flag->race,
               .kind = flag->kind,
               .number = out.number,
               .at = flag->at,
               .limitKmh = flag->limitKmh,
               .laps = flag->laps,
               .greenAt = now + kGreenAfter};
        break;
    case RaceFlagKind::FullCourseYellow:
        if (same && is.limitKmh == order.limitKmh)
            return std::nullopt;
        out.limitKmh = order.limitKmh;
        break;
    case RaceFlagKind::VirtualSafetyCar:
    case RaceFlagKind::Red:
        if (same)
            return std::nullopt;
        break;
    case RaceFlagKind::Chequered:
        out.laps = std::max(1, static_cast<int>(std::floor(leaderLaps)) + 1);
        break;
    }
    return out;
}

// ---- FlagJudge ----

void FlagJudge::set(const std::optional<RaceFlagShown>& flag) {
    const bool same = flag.has_value() == flag_.has_value() &&
                      (!flag || (flag->number == flag_->number && flag->race == flag_->race));
    if (same)
        return;
    if (!flag || !flag_ || flag->kind != flag_->kind || flag->at != flag_->at) {
        spare_ = kSpareAtFirst;
        tooFastFor_ = 0.0;
    }
    flag_ = flag;
}

bool FlagJudge::update(const Moment& moment) {
    // To slow down in (s)
    constexpr double kGrace = 10.0;
    constexpr double kGraceSafetyCar = 6.0;
    constexpr double kTooFast = 5.0;
    constexpr double kTooFastFor = 2.0;
    // Behind the virtual safety car (s)
    constexpr double kMostSpare = 4.0;
    constexpr double kOwes = -0.5;
    constexpr double kOwesFor = 3.0;
    constexpr double kLetsOff = 10.0;
    const FlagNow flag = flagNow(flag_, moment.now);
    letOff_ = js::max(0.0, letOff_ - moment.seconds);
    shown_ = {.flag = flag};
    if (!flag.isNeutral()) {
        tooFastFor_ = 0.0;
        return false;
    }
    const bool safetyCar = flag.kind == RaceFlagKind::VirtualSafetyCar;
    shown_.grace = js::max(0.0, (safetyCar ? kGraceSafetyCar : kGrace) - flag.since);
    if (safetyCar) {
        const double allowed = safetyCarSpeed(moment.own);
        shown_.speed = allowed * 3.6;
        if (!moment.inPits)
            spare_ =
                js::max(-10.0, js::min(kMostSpare, spare_ + (1.0 - js::max(0.0, moment.speed) / allowed) *
                                                                moment.seconds));
        shown_.spare = spare_;
        shown_.tooFast = spare_ < kOwes;
    } else {
        shown_.speed = flag.limitKmh;
        shown_.tooFast = !moment.inPits && moment.speed * 3.6 > *flag.limitKmh + kTooFast;
    }
    if (!moment.judged || shown_.grace > 0.0 || moment.inPits) {
        tooFastFor_ = 0.0;
        return false;
    }
    tooFastFor_ =
        shown_.tooFast ? tooFastFor_ + moment.seconds : js::max(0.0, tooFastFor_ - moment.seconds * 1.5);
    if (tooFastFor_ < (safetyCar ? kOwesFor : kTooFastFor) || letOff_ > 0.0)
        return false;
    tooFastFor_ = 0.0;
    letOff_ = kLetsOff;
    return true;
}

// ---- FlagPasses ----

std::vector<FlagPasses::Owed> FlagPasses::update(const Moment& moment, std::span<const Other> others) {
    // Past it, and behind it again: not with every metre side by side
    constexpr double kPast = 5.0;
    constexpr double kBehind = 2.0;
    /// The flag didn't reach everybody at once (s)
    constexpr double kFirst = 3.0;
    /// Of the flag's pace: whoever is slower may be passed
    constexpr double kSlow = 0.5;
    std::vector<Owed> late;
    const auto other = [others](std::size_t car) -> const Other* {
        const auto it = std::ranges::find(others, car, &Other::car);
        return it != others.end() ? &*it : nullptr;
    };
    std::erase_if(owed_, [&](const Owed& owed) {
        const Other* const it = other(owed.car);
        if (it == nullptr || it->out || it->inPits || it->distance > moment.distance + kBehind ||
            !moment.judged)
            return true;
        if (moment.now < owed.until)
            return false;
        late.push_back(owed);
        return true;
    });
    const bool noPassing = (moment.flag.kind == RaceFlagKind::FullCourseYellow ||
                            moment.flag.kind == RaceFlagKind::VirtualSafetyCar) &&
                           moment.flag.since >= kFirst;
    if (noPassing && moment.judged && !moment.inPits)
        for (const std::size_t car : ahead_) {
            const Other* const it = other(car);
            if (it == nullptr || it->out || it->inPits || it->speed < moment.pace * kSlow ||
                std::ranges::find(owed_, car, &Owed::car) != owed_.end())
                continue;
            if (moment.distance > it->distance + kPast)
                owed_.push_back({.car = car, .until = moment.now + kGiveBack});
        }
    ahead_.clear();
    for (const Other& it : others)
        if (!it.out && it.distance + kPast >= moment.distance)
            ahead_.insert(it.car);
    return late;
}

std::optional<FlagPasses::Owed> FlagPasses::first() const {
    const auto it = std::ranges::min_element(owed_, {}, &Owed::until);
    return it != owed_.end() ? std::optional(*it) : std::nullopt;
}

} // namespace lcd::net
