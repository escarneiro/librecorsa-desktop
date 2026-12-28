#include "hud/gt_like.hpp"

#include "core/js_text.hpp"
#include "core/jsmath.hpp"
#include "hud/cars_about.hpp"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <ranges>
#include <utility>

namespace lcd::hud {

namespace {

using Phase = RaceState::Phase;
using Standing = RaceState::Standing;

/// A gap's change under this is none (s)
constexpr double kSteady = 0.05;

int overlapStep(double z) {
    const double share = js::max(0.0, js::min(1.0, (Radar::kCarLength - std::abs(z)) / Radar::kCarLength));
    return share >= 2.0 / 3.0 ? 3 : share >= 1.0 / 3.0 ? 2 : share >= 0.02 ? 1 : 0;
}

std::optional<double> sessionBest(const BladeInputs& in) {
    std::optional<double> best =
        in.bestLapTimeMs && *in.bestLapTimeMs > 0.0 ? in.bestLapTimeMs : std::nullopt;
    if (in.race && in.race->best && *in.race->best > 0.0 && (!best || *in.race->best < *best))
        best = in.race->best;
    return best;
}

bool slower(double ms, const std::optional<double>& best) {
    return best && *best > 0.0 && ms > *best + 0.5;
}

} // namespace

BlindSpot blindSpot(std::span<const BesideCar> cars) {
    BlindSpot out;
    for (const BesideCar& car : cars) {
        const double aside = std::abs(car.x);
        if (!(aside >= Radar::kCarWidth * 0.75 && aside <= Radar::kCarWidth * 2.4))
            continue;
        int& side = car.x > 0.0 ? out.right : out.left;
        side = std::max(side, overlapStep(car.z));
    }
    return out;
}

std::optional<ArcBand> arcBand(std::span<const ScreenBox> boxes, double from, double to, double screen,
                               double want) {
    constexpr double kMargin = 12.0;
    /// Of what they want: never smaller
    constexpr double kLeast = 0.4;
    struct Span {
        double top;
        double bottom;
    };
    std::vector<Span> taken;
    for (const ScreenBox& box : boxes)
        if (box.right > from && box.left < to && box.bottom > box.top)
            taken.push_back({box.top - kMargin, box.bottom + kMargin});
    std::ranges::stable_sort(taken, {}, &Span::top);
    const double middle = screen / 2.0;
    std::optional<ArcBand> best;
    double bestOff = 0.0;
    Span tallest{middle, middle};
    const auto consider = [&](double a, double b) {
        if (b - a > tallest.bottom - tallest.top)
            tallest = {a, b};
        if (b - a < want)
            return;
        const double top = js::min(b - want, js::max(a, middle - want / 2.0));
        const double off = std::abs(top + want / 2.0 - middle);
        if (!best || off < bestOff) {
            bestOff = off;
            best = ArcBand{top, want};
        }
    };
    double free = kMargin;
    for (const Span& span : taken) {
        if (span.top > free)
            consider(free, span.top);
        free = js::max(free, span.bottom);
    }
    if (screen - kMargin > free)
        consider(free, screen - kMargin);
    if (best)
        return best;
    if (tallest.bottom - tallest.top < want * kLeast)
        return std::nullopt;
    return ArcBand{tallest.top, tallest.bottom - tallest.top};
}

double gapBar(double gap) {
    constexpr double kFull = 10.0;
    return std::isfinite(gap) ? js::min(1.0, std::log1p(std::abs(gap)) / std::log1p(kFull)) : 0.0;
}

void LapGapTrends::sample(std::uint64_t runId, double laps, const std::map<std::size_t, double>& gaps) {
    if (run_ != runId) {
        run_ = runId;
        cars_.clear();
        slot_ = -1;
    }
    if (!std::isfinite(laps) || laps < 0.0)
        return;
    const auto slot = static_cast<std::int64_t>(std::floor(laps * kSlots));
    if (slot == slot_)
        return;
    if (slot < slot_)
        cars_.clear();
    slot_ = slot;
    const int lap = static_cast<int>(slot / kSlots);
    const auto at = static_cast<std::size_t>(slot % kSlots);
    for (const auto& [car, gap] : gaps) {
        if (!std::isfinite(gap))
            continue;
        const auto [it, fresh] = cars_.try_emplace(car);
        Samples& seen = it->second;
        if (fresh)
            seen.lap.fill(-1);
        seen.before = lap > 0 && seen.lap[at] == lap - 1 ? std::optional(seen.gap[at]) : std::nullopt;
        seen.gap[at] = gap;
        seen.lap[at] = lap;
    }
}

std::optional<GapTrend> LapGapTrends::of(std::size_t car, double gap) const {
    const auto it = cars_.find(car);
    if (it == cars_.end() || !it->second.before || !std::isfinite(gap))
        return std::nullopt;
    const double change = std::abs(gap) - std::abs(*it->second.before);
    if (std::abs(change) < kSteady)
        return GapTrend::Steady;
    return change < 0.0 ? GapTrend::Closing : GapTrend::Opening;
}

std::vector<std::optional<std::size_t>> gtOrder(std::size_t count, std::size_t me) {
    constexpr std::size_t kRows = 8;
    constexpr std::size_t kFirst = 3;
    std::vector<std::optional<std::size_t>> out;
    if (count <= kRows || me < kRows - 1) {
        for (std::size_t i = 0; i < std::min(count, kRows); i++)
            out.emplace_back(i);
        return out;
    }
    const std::size_t span = kRows - kFirst;
    const std::size_t start = std::min(std::max(kFirst, me - 2), count - span);
    for (std::size_t i = 0; i < kFirst; i++)
        out.emplace_back(i);
    out.emplace_back();
    for (std::size_t i = start; i < start + span; i++)
        out.emplace_back(i);
    return out;
}

void Overtakes::update(std::uint64_t runId, const RaceState* race, double lapLength, double nowMs) {
    /// A pass happens beside the player (m)
    constexpr double kNear = 150.0;
    /// Behind the one that shows
    constexpr std::size_t kWaiting = 3;
    if (race == nullptr) {
        *this = {};
        return;
    }
    const bool racing = race->phase == Phase::Racing && !race->formation;
    const auto me = std::ranges::find(race->order, true, &Standing::player);
    const bool same = run_ == runId;
    run_ = runId;
    std::vector<std::size_t> passed;
    if (same && racing && me != race->order.end() && !me->inPits && !me->finished && !me->out) {
        for (const Ahead& before : ahead_) {
            const auto car = std::ranges::find(race->order, before.car, &Standing::car);
            if (car == race->order.end() || car <= me || before.inPits || car->inPits || car->out ||
                car->finished || car->disqualified)
                continue;
            if (lapLength > 0.0) {
                const double apart = std::fmod(std::abs(car->s - me->s), lapLength);
                if (js::min(apart, lapLength - apart) > kNear)
                    continue;
            } else if (std::abs(car->gap - me->gap) > 2.0) {
                continue;
            }
            passed.push_back(car->car);
        }
    }
    // The one that was the farthest ahead shows last
    for (std::size_t i = passed.size(); i-- > 0;) {
        if (queue_.empty())
            shownAt_ = nowMs;
        queue_.push_back({next_ + i, passed[i]});
        if (queue_.size() > kWaiting + 1)
            queue_.erase(queue_.begin() + 1);
    }
    next_ += passed.size();
    ahead_.clear();
    if (racing && me != race->order.end())
        for (auto it = race->order.begin(); it != me; ++it)
            ahead_.push_back({it->car, it->inPits});
}

std::optional<Overtakes::Card> Overtakes::now(double nowMs) {
    while (!queue_.empty() && nowMs - shownAt_ >= kShown) {
        queue_.erase(queue_.begin());
        shownAt_ += kShown;
        if (nowMs - shownAt_ >= kShown)
            shownAt_ = nowMs;
    }
    return queue_.empty() ? std::nullopt : std::optional(queue_.front());
}

std::optional<Countdown> countdown(const RaceState& race, std::optional<double> sinceGo) {
    using Kind = Countdown::Kind;
    using Stage = Formation::Stage;
    constexpr int kWait = 10;
    constexpr int kLights = 5;
    constexpr double kGo = 1200.0;
    if (race.phase == Phase::Lights) {
        if (race.lights > 0)
            return Countdown{Kind::Lights, kLights, std::min(kLights, race.lights), std::nullopt};
        if (race.gridFor && *race.gridFor > 0.0 && *race.gridFor <= kWait) {
            const int left = static_cast<int>(std::ceil(*race.gridFor));
            return Countdown{Kind::Wait, kWait, left, left};
        }
        return std::nullopt;
    }
    if (race.phase != Phase::Racing)
        return std::nullopt;
    if (race.formation) {
        const Stage stage = race.formation->stage;
        if (stage == Stage::Rolling || stage == Stage::Ready)
            return std::nullopt;
        const int left = stage == Stage::Three ? 3 : stage == Stage::Two ? 2 : 1;
        return Countdown{Kind::Rolling, 3, left, left};
    }
    if (sinceGo && *sinceGo >= 0.0 && *sinceGo < kGo)
        return Countdown{Kind::Go, 0, 0, std::nullopt};
    return std::nullopt;
}

CountdownCue countdownCue(const std::optional<Countdown>& before, const std::optional<Countdown>& now) {
    using Kind = Countdown::Kind;
    constexpr int kPipsFrom = 5;
    if (!now)
        return CountdownCue::None;
    const bool same = before && before->kind == now->kind;
    switch (now->kind) {
    case Kind::Go:
        return before && before->kind == Kind::Lights ? CountdownCue::Go : CountdownCue::None;
    case Kind::Wait:
        return (!same || now->full < before->full) && now->full <= kPipsFrom ? CountdownCue::Pip
                                                                             : CountdownCue::None;
    case Kind::Lights:
        return now->full > (same ? before->full : 0) ? CountdownCue::Pip : CountdownCue::None;
    case Kind::Rolling:
        break;
    }
    return CountdownCue::None;
}

bool pitPanelShown(const std::optional<PitReading>& pit, bool inLane, const RaceState* race) {
    if (!pit || (race != nullptr && race->phase != Phase::Racing))
        return false;
    switch (pit->phase) {
    case PitPhase::Lane:
    case PitPhase::Box:
    case PitPhase::Servicing:
    case PitPhase::Released:
        return true;
    default:
        return inLane;
    }
}

StopTime stopTime(const PitReading& pit) {
    constexpr double kUsual = 2.6;
    if ((pit.phase == PitPhase::Servicing || pit.phase == PitPhase::Released) && pit.total > 0.0)
        return {pit.total, true};
    return {js::max(kUsual, pit.orders.repair ? js::max(0.0, pit.repair) : 0.0), false};
}

double limitBar(double kmh, double limit) {
    if (!(limit > 0.0) || !std::isfinite(kmh))
        return 0.0;
    return js::min(1.0, js::max(0.0, std::abs(kmh) / limit * kLimitAt));
}

DialScale dialScale(double redline) {
    constexpr std::array kSteps{500.0, 1000.0, 2000.0, 2500.0, 5000.0};
    constexpr double kNumbers = 10.0;
    /// The red goes on past its beginning
    constexpr double kRoom = 1.04;
    const double want = (std::isfinite(redline) && redline > 0.0 ? redline : 8000.0) * kRoom;
    DialScale out;
    for (const double step : kSteps) {
        out = {std::ceil(want / step) * step, step};
        if (out.top / step <= kNumbers)
            break;
    }
    return out;
}

std::string dialMark(double rpm) {
    const double thousands = rpm / 1000.0;
    return thousands == std::floor(thousands) ? js::text(thousands) : js::toFixed(thousands, 1);
}

void TimingEvents::update(std::uint64_t runId, int lap, const BladeInputs& in, double nowMs) {
    if (event_ && nowMs - since_ >= kShown)
        event_.reset();
    const Seen now{runId,          lap, in.currentSector, in.outLap, in.bestSectorTimesMs, in.bestLapTimeMs,
                   sessionBest(in)};
    const std::optional<Seen> before = std::exchange(before_, now);
    if (!before || (before->run == runId && before->lap == lap && before->sector == in.currentSector))
        return;
    id_++;
    if (before->run != runId) {
        event_.reset();
        return;
    }
    if (before->outLap)
        return;
    const bool lapDone = before->lap != lap;
    const auto sector = static_cast<std::size_t>(std::clamp(before->sector, 1, 3) - 1);
    const double ms = lapDone ? in.lastLapTimeMs.value_or(0.0) : in.sectorTimesMs[sector];
    const std::optional<double>& best = lapDone ? before->best : before->bestSectors[sector];
    const bool known = best && *best > 0.0;
    // A first time through a sector isn't told of, a first lap is
    if (ms == 0.0 || (!lapDone && !known))
        return;
    const Tone mine = in.race ? Tone::Gain : Tone::Best;
    Tone mark = slower(ms, best) ? Tone::Caution : mine;
    if (lapDone && before->sessionBest && ms <= *before->sessionBest + 0.5)
        mark = Tone::Best;
    event_ = {id_, lapDone ? 0 : before->sector, ms, known ? std::optional(ms - *best) : std::nullopt, mark};
    since_ = nowMs;
}

std::optional<int> GearHint::update(const Frame& f) {
    /// Of the shift point, that the gear may reach at the corner's speed
    constexpr double kReach = 0.94;
    if (f.gear >= 1 && f.kmh > 25.0 && f.grip > 0.95 && f.slip < 0.3 && f.rpm > 0.0) {
        const double ratio = f.rpm / f.kmh;
        const auto [it, fresh] = ratios_.try_emplace(f.gear, ratio);
        if (!fresh)
            it->second += (ratio - it->second) * 0.08;
    }
    const double target = f.corner.target;
    if (!f.autopilot && f.gear >= 2 && target > 0.0 &&
        (f.corner.urgency >= 0.35 || (f.brake > 0.25 && target < f.kmh - 8.0))) {
        for (const auto& [gear, ratio] : ratios_) {
            if (gear > f.gear)
                break;
            if (f.full * kReach / ratio < target)
                continue;
            // The one under it has to be known too, as it might do
            if (gear == 1 || ratios_.contains(gear - 1))
                lowest_ = std::min(lowest_.value_or(gear), gear);
            break;
        }
    } else if (f.throttle > 0.5 || f.kmh < 20.0) {
        lowest_.reset();
    }
    return lowest_ && *lowest_ < f.gear ? lowest_ : std::nullopt;
}

bool brakeNow(const CornerCall& corner, bool autopilot, double kmh, double brake) {
    return !autopilot && corner.urgency >= 0.95 && kmh > 40.0 && brake < 0.5;
}

} // namespace lcd::hud
