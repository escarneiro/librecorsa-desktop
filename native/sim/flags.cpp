#include "sim/flags.hpp"

#include "core/jsmath.hpp"
#include "sim/lap_ring.hpp"
#include "sim/vehicle_parts.hpp"

#include <algorithm>
#include <cmath>

namespace lcd {

namespace {

/// Its number, which each of them has as `car`
template <class List> auto found(List& list, std::size_t car) {
    return std::ranges::find(list, car, &std::ranges::range_value_t<List>::car);
}

/// Too fast behind the safety car by more than this (s)
constexpr double kTooFast = -0.5;

// A place has to be given back within this time, after some seconds in which nothing is said against it (s)
constexpr double kGiveBack = 15.0;
constexpr double kGiveBackBy = 3.0 + kGiveBack;

/// Behind the player by no more than this (m), and at its speed (s)
bool within(double behind, double speed, double metres, double seconds) {
    return behind > 0.0 && behind <= metres && behind / js::max(5.0, speed) <= seconds;
}

} // namespace

void YellowZones::update(double seconds, std::span<const Danger> dangers, double length) {
    // Two so near each other are worse than one (m)
    constexpr double kTogether = 250.0;
    // The cause of a double one has to last, or to be gone, for so long (s)
    constexpr double kRises = 0.5;
    constexpr double kFalls = 2.0;
    length_ = length;
    std::vector<Zone> now;
    for (const Danger& danger : dangers) {
        const auto before = found(zones_, danger.car);
        Zone zone = before != zones_.end() ? *before : Zone{.car = danger.car};
        zone.s = danger.s;
        const bool near = std::ranges::any_of(dangers, [&](const Danger& other) {
            return &other != &danger && std::abs(wrapHalf(other.s - danger.s, length)) < kTogether;
        });
        if (danger.grave || near) {
            zone.lasts += seconds;
            zone.gone = 0.0;
            if (zone.lasts >= kRises)
                zone.isDouble = true;
        } else {
            zone.gone += seconds;
            zone.lasts = 0.0;
            if (zone.gone >= kFalls)
                zone.isDouble = false;
        }
        now.push_back(zone);
    }
    zones_ = std::move(now);
}

Yellow YellowZones::at(double s, std::optional<std::size_t> except) const {
    constexpr double kBefore = 350.0;
    constexpr double kPast = 40.0;
    Yellow out = Yellow::None;
    for (const Zone& zone : zones_) {
        const double ahead = std::fmod(std::fmod(zone.s - s, length_) + length_ * 1.5, length_) - length_ / 2.0;
        if (zone.car == except || ahead > kBefore || ahead < -kPast)
            continue;
        if (zone.isDouble)
            return Yellow::Double;
        out = Yellow::Single;
    }
    return out;
}

bool YellowZones::isOutFor(std::size_t car) const {
    return found(zones_, car) != zones_.end();
}

double safetyCarSpeed(double own) {
    constexpr double kSlowest = 18.0;
    return js::max(kSlowest, js::min(kSafetyCarFastest, js::max(0.0, own) / 3.6 * kSafetyCarPace));
}

void SafetyCar::comeOut(double now) {
    // Not again before this (s)
    constexpr double kApart = 90.0;
    // To begin with: time to react in, and so much to spare
    constexpr double kGrace = 4.0;
    constexpr double kSpare = 1.2;
    stage_ = Stage::Out;
    stageFor_ = 0.0;
    causeFor_ = 0.0;
    spare_ = kSpare;
    grace_ = kGrace;
    tooFastFor_ = 0.0;
    letOff_ = 0.0;
    notBefore_ = now + kApart;
}

void SafetyCar::judge(const Moment& of, double allowed, std::vector<Call>& calls) {
    // For so long, and then not again for a while (s)
    constexpr double kAllowed = 3.0;
    constexpr double kOnceIn = 10.0;
    const double speed = js::max(0.0, of.speed);
    spare_ = js::max(-10.0, js::min(15.0, spare_ + (1.0 - speed / allowed) * of.seconds));
    if (grace_ > 0.0 || spare_ >= kTooFast) {
        tooFastFor_ = js::max(0.0, tooFastFor_ - of.seconds * 1.5);
        return;
    }
    tooFastFor_ += of.seconds;
    if (tooFastFor_ >= kAllowed && letOff_ <= 0.0) {
        tooFastFor_ = 0.0;
        letOff_ = kOnceIn;
        calls.push_back(Call::TooFast);
    }
}

std::vector<SafetyCar::Call> SafetyCar::update(const Moment& of, Dice& dice) {
    // Not right after the start, where a double yellow has to last so long, and how long it stays (s)
    constexpr double kEarliest = 15.0;
    constexpr double kCauseLasts = 6.5;
    constexpr double kShortest = 14.0;
    constexpr double kLongest = 30.0;
    // Goes in so long after it was announced (s)
    constexpr double kEnds = 10.0;
    constexpr double kEndsWithin = 5.0;
    constexpr double kApart = 90.0;
    std::vector<Call> calls;
    if (!of.racing) {
        causeFor_ = 0.0;
        greenAt_ = of.now;
        stage_ = Stage::In;
        return calls;
    }
    const double allowed = safetyCarSpeed(of.own);
    allowed_ = allowed * 3.6;

    if (stage_ == Stage::In) {
        const double racingFor = greenAt_ ? js::max(0.0, of.now - *greenAt_) : of.now;
        if (racingFor < kEarliest || of.now < notBefore_ || of.closing) {
            causeFor_ = 0.0;
            return calls;
        }
        causeFor_ = of.doubleYellow ? causeFor_ + of.seconds : js::max(0.0, causeFor_ - of.seconds * 3.0);
        if (of.wreck || (of.doubleYellow && causeFor_ >= kCauseLasts)) {
            comeOut(of.now);
            calls.push_back(Call::Out);
        }
        return calls;
    }

    stageFor_ += of.seconds;
    if (grace_ > 0.0)
        grace_ = js::max(0.0, grace_ - of.seconds);
    if (letOff_ > 0.0)
        letOff_ = js::max(0.0, letOff_ - of.seconds);
    if (of.judged)
        judge(of, allowed, calls);

    if (stage_ == Stage::Out) {
        const bool clear = !of.wreck && !of.doubleYellow;
        if ((stageFor_ >= kShortest && clear) || stageFor_ >= kLongest || of.closing) {
            stage_ = Stage::Ending;
            stageFor_ = 0.0;
            endingFor_ = kEnds + dice() * kEndsWithin;
            calls.push_back(Call::Ending);
        }
    } else if (stageFor_ >= endingFor_) {
        if (of.judged && spare_ < kTooFast && letOff_ <= 0.0)
            calls.push_back(Call::TooFastAtEnd);
        stage_ = Stage::In;
        notBefore_ = of.now + kApart;
        calls.push_back(Call::In);
    }
    return calls;
}

std::optional<SafetyCar::Shown> SafetyCar::shown() const {
    if (!isOut())
        return std::nullopt;
    return Shown{.ending = stage_ == Stage::Ending,
                 .spare = js::round(spare_ * 100.0) / 100.0,
                 .grace = js::max(0.0, js::round(grace_ * 10.0) / 10.0),
                 .speed = js::round(allowed_)};
}

std::vector<YellowPasses::Call> YellowPasses::update(double seconds, double distance,
                                                     std::span<const Rival> rivals, Yellow flag, bool judged) {
    // So far behind it (m), for so long (s)
    constexpr double kBehind = 1.5;
    constexpr double kStays = 0.6;
    constexpr double kPenalty = 5.0;
    constexpr double kWorsePenalty = 10.0;
    using Kind = Call::Kind;
    std::vector<Call> calls;
    if (judged && knows_ && flag != Yellow::None)
        for (const Rival& rival : rivals) {
            if (std::ranges::find(ahead_, rival.car) == ahead_.end() || rival.distance >= distance || rival.free ||
                owes(rival.car))
                continue;
            owed_.push_back({.car = rival.car, .isDouble = flag == Yellow::Double});
            calls.push_back({.kind = Kind::GiveBack, .car = rival.car, .isDouble = flag == Yellow::Double});
        }
    // The newest first
    for (std::size_t i = owed_.size(); i-- > 0;) {
        Owed& of = owed_[i];
        const auto rival = found(rivals, of.car);
        const auto done = [&](std::optional<Call> call) {
            if (call)
                calls.push_back(*call);
            owed_.erase(owed_.begin() + static_cast<std::ptrdiff_t>(i));
        };
        if (rival == rivals.end() || rival->gone) {
            done({});
            continue;
        }
        if (!judged)
            continue;
        of.since += seconds;
        of.behind = rival->distance >= distance + kBehind ? of.behind + seconds : 0.0;
        if (of.behind >= kStays)
            done(Call{.kind = Kind::Returned, .car = of.car, .isDouble = of.isDouble});
        else if (of.since >= kGiveBackBy)
            done(Call{.kind = Kind::Penalty,
                      .car = of.car,
                      .isDouble = of.isDouble,
                      .seconds = of.isDouble || owed_.size() > 1 ? kWorsePenalty : kPenalty});
    }
    ahead_.clear();
    for (const Rival& rival : rivals)
        if (rival.distance > distance)
            ahead_.push_back(rival.car);
    knows_ = true;
    return calls;
}

void YellowPasses::goBack(double seconds) {
    std::erase_if(owed_, [seconds](const Owed& of) { return of.since <= seconds; });
    for (Owed& of : owed_) {
        of.since -= seconds;
        of.behind = 0.0;
    }
    ahead_.clear();
    knows_ = false;
}

bool YellowPasses::owes(std::size_t car) const {
    return found(owed_, car) != owed_.end();
}

std::optional<YellowPasses::Shown> YellowPasses::shown() const {
    if (owed_.empty())
        return std::nullopt;
    const Owed& of = owed_.front();
    const double left = js::min(kGiveBack, js::max(0.0, kGiveBackBy - of.since));
    return Shown{.car = of.car, .isDouble = of.isDouble, .left = left, .share = left / kGiveBack};
}

bool BlueFlags::shows(double behind, double speed) {
    return within(behind, speed, 90.0, 1.2);
}

std::vector<BlueFlags::Call> BlueFlags::update(double seconds, std::span<const Lapper> lappers) {
    // Once out it stays a little longer than it takes to bring it out (m, s)
    constexpr double kStays = 125.0;
    constexpr double kStaysFor = 1.8;
    // Held up for so long (s)
    constexpr double kWarns = 6.0;
    constexpr double kPunishes = 14.0;
    constexpr double kAgain = 10.0;
    constexpr double kPenalty = 5.0;
    std::vector<Call> calls;
    std::map<std::size_t, Held> still;
    std::optional<Lapper> nearest;
    for (const Lapper& lapper : lappers) {
        const auto before = held_.find(lapper.car);
        const bool known = before != held_.end();
        const bool out = shows(lapper.behind, lapper.speed);
        if (!out && !(known && within(lapper.behind, lapper.speed, kStays, kStaysFor)))
            continue;
        Held held = known ? before->second : Held{.nextPenalty = kPunishes};
        if (out) {
            held.seconds += seconds;
            if (!held.warned && held.seconds >= kWarns) {
                held.warned = true;
                calls.push_back({.car = lapper.car});
            }
            if (held.seconds >= held.nextPenalty) {
                held.nextPenalty += kAgain;
                calls.push_back({.car = lapper.car, .seconds = kPenalty});
            }
        }
        still.emplace(lapper.car, held);
        if (!nearest || lapper.behind < nearest->behind)
            nearest = lapper;
    }
    held_ = std::move(still);
    shown_ = nearest ? std::optional(Shown{.car = nearest->car, .warned = held_.at(nearest->car).warned})
                     : std::nullopt;
    return calls;
}

} // namespace lcd
