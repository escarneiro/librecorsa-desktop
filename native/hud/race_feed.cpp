#include "hud/race_feed.hpp"

#include "core/jsmath.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace lcd::hud {

namespace {

using Standing = RaceState::Standing;
using Phase = RaceState::Phase;

/// Who leads for so long is the new leader (ms)
constexpr double kLeadHold = 1500.0;
/// The first car farther back than this is a race gone back in time (m)
constexpr double kRewind = 30.0;
/// ms
constexpr double kFaster = 0.5;

// Between two cards, and how long one may wait (ms)
constexpr double kCardGap = 600.0;
constexpr double kStale = 20000.0;
constexpr std::size_t kMostWaiting = 6;

// Of a battle (s): how near, how near to attack, a change that is none (a lap), and when it is over
constexpr double kBattleGap = 1.0;
constexpr double kAttackGap = 0.3;
constexpr double kStableRate = 0.05;
constexpr double kBattleBreak = 1.6;
constexpr std::size_t kForecastLaps = 2;
constexpr std::size_t kTrendLaps = 3;
// ms
constexpr double kBattleOn = 15000.0;
constexpr double kBattleOff = 25000.0;
constexpr double kBattleSettles = 3000.0;
constexpr std::size_t kTopPlaces = 10;

bool runs(const Standing& it) {
    return !it.out && !it.finished && !it.inPits && !it.box;
}

double gapAt(const std::vector<Standing>& order, std::size_t i) {
    return order[i].interval.value_or(order[i].gap - order[i - 1].gap);
}

std::pair<std::size_t, std::size_t> pairOf(const Standing& a, const Standing& b) {
    return std::minmax(a.car, b.car);
}

} // namespace

std::vector<RaceEvent> RaceEventDetector::update(const RaceState& race, double nowMs) {
    const auto& order = race.order;
    if (race.phase == Phase::Lights || order.empty()) {
        reset();
        return {};
    }
    double furthest = -std::numeric_limits<double>::infinity();
    for (const Standing& it : order)
        furthest = std::max(furthest, it.distance);
    if (primed_ && furthest_ && furthest < *furthest_ - kRewind)
        reset();
    furthest_ = std::max(furthest_.value_or(furthest), furthest);

    std::vector<RaceEvent> out;
    const bool primed = primed_;
    const auto of = [](RaceEvent::Kind kind, const Standing& it) {
        RaceEvent event;
        event.kind = kind;
        event.car = it.car;
        event.player = it.player;
        return event;
    };

    for (const Standing& it : order) {
        const auto [at, isNew] = cars_.try_emplace(it.car, Seen{it.out, it.stops, {}});
        Seen& seen = at->second;
        if (isNew && primed)
            continue;
        if (it.box)
            seen.box = it.box->total;
        if (primed && it.out && !seen.out && !it.disqualified)
            out.push_back(of(RaceEvent::Kind::Retired, it));
        if (primed && it.stops > seen.stops) {
            RaceEvent& stop = out.emplace_back(of(RaceEvent::Kind::PitStop, it));
            stop.stationary = seen.box;
            stop.tyres = it.tyres;
        }
        if (it.stops != seen.stops)
            seen.box.reset();
        seen.out = it.out;
        seen.stops = it.stops;
    }

    const auto winner = std::ranges::find_if(order, &Standing::finished);
    if (winner != order.end() && !won_) {
        won_ = true;
        if (primed)
            out.push_back(of(RaceEvent::Kind::Winner, *winner));
    }

    // On the first lap the lead changes without a word
    const Standing& lead = order.front();
    if (!primed || won_ || lead.car == leader_ || lead.lap < 2 || lead.out) {
        leader_ = lead.car;
        candidate_.reset();
    } else if (!candidate_ || candidate_->first != lead.car) {
        candidate_ = {lead.car, nowMs};
    } else if (nowMs - candidate_->second >= kLeadHold) {
        leader_ = lead.car;
        candidate_.reset();
        out.emplace_back(of(RaceEvent::Kind::NewLeader, lead)).lap = lead.lap;
    }

    // The race's first best lap is no news, nor is one from the grid
    const Standing* holder = nullptr;
    for (const Standing& it : order)
        if (it.best && *it.best != 0.0 && (holder == nullptr || *it.best < *holder->best))
            holder = &it;
    if (holder != nullptr && (!best_ || *holder->best < *best_ - kFaster)) {
        const bool first = !best_;
        best_ = holder->best;
        if (primed && !first && holder->lap >= 3)
            out.emplace_back(of(RaceEvent::Kind::FastestLap, *holder)).lapMs = *holder->best;
    }
    primed_ = true;
    return out;
}

void RaceCards::push(const std::vector<RaceEvent>& events, double nowMs) {
    using Kind = RaceEvent::Kind;
    for (const RaceEvent& event : events) {
        std::erase_if(waiting_, [&](const auto& it) {
            const RaceEvent& old = it.first;
            return old.kind == event.kind &&
                   (event.kind == Kind::FastestLap || event.kind == Kind::NewLeader || old.car == event.car);
        });
        waiting_.emplace_back(event, nowMs);
    }
    // The first of the least important
    while (waiting_.size() > kMostWaiting)
        waiting_.erase(std::ranges::min_element(waiting_, {}, [](const auto& it) { return it.first.kind; }));
}

const std::optional<RaceCards::Card>& RaceCards::current(double nowMs, bool hold) {
    if (card_ && nowMs - card_->since >= kShown) {
        card_.reset();
        freeAt_ = nowMs + kCardGap;
    }
    if (card_)
        return card_;
    std::erase_if(waiting_, [&](const auto& it) {
        return it.first.kind != RaceEvent::Kind::Winner && nowMs - it.second >= kStale;
    });
    if (hold || nowMs < freeAt_ || waiting_.empty())
        return card_;
    // max_element gives the first of equals
    const auto next = std::ranges::max_element(waiting_, {}, [](const auto& it) { return it.first.kind; });
    card_ = Card{next->first, ++count_, nowMs};
    waiting_.erase(next);
    return card_;
}

void RaceCards::clear() {
    waiting_.clear();
    card_.reset();
    freeAt_ = 0.0;
}

std::optional<BattleForecast> battleForecast(const std::vector<double>& gaps, double gapNow, int lapsLeft) {
    using Kind = BattleForecast::Kind;
    if (gaps.size() < kForecastLaps + 1)
        return {};
    if (gapNow <= kAttackGap)
        return BattleForecast{Kind::Attacking};
    // A line through the last ones
    const std::size_t n = std::min(gaps.size(), kTrendLaps + 1);
    const double* y = gaps.data() + (gaps.size() - n);
    const double middle = static_cast<double>(n - 1) / 2.0;
    double sum = 0.0;
    for (std::size_t i = 0; i < n; i++)
        sum += y[i];
    const double mean = sum / static_cast<double>(n);
    double up = 0.0;
    double down = 0.0;
    for (std::size_t i = 0; i < n; i++) {
        const double x = static_cast<double>(i) - middle;
        up += x * (y[i] - mean);
        down += x * x;
    }
    const double slope = up / down;
    if (slope <= -kStableRate) {
        BattleForecast out{Kind::Closing, -slope, {}};
        const double laps = js::max(1.0, std::ceil((gapNow - kAttackGap) / out.rate));
        if (laps <= lapsLeft)
            out.laps = static_cast<int>(laps);
        return out;
    }
    if (slope >= kStableRate)
        return BattleForecast{Kind::PullingAway, slope, {}};
    return BattleForecast{Kind::Stable};
}

bool playerDrives(const RaceState& race) {
    const auto me = std::ranges::find_if(race.order, &Standing::player);
    return me != race.order.end() && !me->out && !me->finished;
}

std::optional<Battle> BattleTracker::update(const RaceState& race, double nowMs, bool own) {
    const auto& order = race.order;
    if (race.phase == Phase::Lights || order.size() < 2) {
        reset();
        return {};
    }

    // Each gap at the lap line, as long as the car ahead stays the same
    for (std::size_t i = 0; i < order.size(); i++) {
        const Standing& it = order[i];
        if (i == 0 || !runs(it) || !runs(order[i - 1])) {
            history_.erase(it.car);
            continue;
        }
        const std::size_t ahead = order[i - 1].car;
        const auto known = history_.find(it.car);
        if (known == history_.end() || known->second.ahead != ahead || it.lap < known->second.lap) {
            history_.insert_or_assign(it.car, History{ahead, it.lap, {}});
        } else if (it.lap > known->second.lap) {
            History& history = known->second;
            history.lap = it.lap;
            history.gaps.push_back(gapAt(order, i));
            if (history.gaps.size() > kTrendLaps + 2)
                history.gaps.erase(history.gaps.begin());
        }
    }

    // Not on the first lap, which is everybody's battle
    std::map<Pair, double> close;
    if (order.front().lap >= 2)
        for (std::size_t i = 1; i < order.size(); i++) {
            if (!runs(order[i]) || !runs(order[i - 1]) || gapAt(order, i) > kBattleGap)
                continue;
            const Pair pair = pairOf(order[i - 1], order[i]);
            const auto since = closeSince_.find(pair);
            close.emplace(pair, since != closeSince_.end() ? since->second : nowMs);
        }
    closeSince_ = std::move(close);

    if (shown_ && own && std::ranges::none_of(order, [&](const Standing& it) {
            return it.player && (it.car == shown_->pair.first || it.car == shown_->pair.second);
        }))
        shown_.reset();
    if (shown_) {
        const auto first = std::ranges::find_if(order, [&](const Standing& it) {
            return it.car == shown_->pair.first || it.car == shown_->pair.second;
        });
        const auto i = static_cast<std::size_t>(first - order.begin());
        const bool together = i + 1 < order.size() && pairOf(order[i], order[i + 1]) == shown_->pair &&
                              runs(order[i]) && runs(order[i + 1]) && gapAt(order, i + 1) <= kBattleBreak;
        if (!together || nowMs - shown_->since >= kBattleOn) {
            shown_.reset();
            offUntil_ = nowMs + kBattleOff;
            return {};
        }
        return view(race, i);
    }
    if (nowMs < offUntil_)
        return {};

    // The player's first, then another than the last one, then the closest
    std::optional<std::size_t> pick;
    bool players = false;
    bool same = true;
    double nearest = std::numeric_limits<double>::infinity();
    for (std::size_t i = 1; i < order.size(); i++) {
        const Pair pair = pairOf(order[i - 1], order[i]);
        const auto since = closeSince_.find(pair);
        if (since == closeSince_.end() || nowMs - since->second < kBattleSettles)
            continue;
        const bool player = order[i].player || order[i - 1].player;
        if (!player && (own || i + 1 > kTopPlaces))
            continue;
        const bool last = pair == last_;
        const double gap = gapAt(order, i);
        if (!pick || (player != players ? player : last != same ? !last : gap < nearest)) {
            pick = i;
            players = player;
            nearest = gap;
            same = last;
        }
    }
    if (!pick)
        return {};
    shown_ = Shown{pairOf(order[*pick - 1], order[*pick]), nowMs};
    last_ = shown_->pair;
    count_++;
    return view(race, *pick - 1);
}

Battle BattleTracker::view(const RaceState& race, std::size_t ahead) const {
    const Standing& first = race.order[ahead];
    const Standing& second = race.order[ahead + 1];
    const auto history = history_.find(second.car);
    const bool known = history != history_.end() && history->second.ahead == first.car;
    const double gap = gapAt(race.order, ahead + 1);
    return {
        .position = static_cast<int>(ahead) + 1,
        .ahead = first.car,
        .behind = second.car,
        .gap = gap,
        .forecast = battleForecast(known ? history->second.gaps : std::vector<double>{}, gap,
                                   std::max(0, race.laps.value_or(0) - second.lap + 1)),
        .id = count_,
    };
}

FinalLap finalLap(const RaceState& race) {
    if (race.phase != Phase::Racing || !race.laps || *race.laps == 0)
        return {};
    const auto isOut = [](const Standing& it) { return it.out || it.disqualified; };
    const int laps = *race.laps;
    const auto& order = race.order;
    const bool flag =
        std::ranges::any_of(order, [&](const Standing& it) { return it.finished && !isOut(it); });
    const auto leader = std::ranges::find_if_not(order, isOut);
    FinalLap out;
    out.race = flag || (leader != order.end() ? leader->lap : race.lap) >= laps;
    const auto me = std::ranges::find_if(order, &Standing::player);
    if (me != order.end() && (me->finished || isOut(*me)))
        return out;
    // A lap down it is the next one that the player starts: the flag will be out by its end
    out.player =
        race.lap >= laps || flag ||
        (out.race && leader != order.end() && me != order.end() && leader != me && me->s <= leader->s);
    return out;
}

bool FinalLapCue::update(const RaceState* race, double nowMs) {
    if (race == nullptr) {
        *this = {};
        return false;
    }
    if (race->phase == Phase::Finished)
        return false;
    // Armed at the lights and on the way to a rolling start: a race of one lap starts with its last
    if (race->phase == Phase::Lights || race->formation || !finalLap(*race).race) {
        armed_ = true;
        since_.reset();
        return false;
    }
    if (std::exchange(armed_, false))
        since_ = nowMs;
    return since_ && nowMs - *since_ < kShown;
}

std::optional<double> raceLapsToGo(const RaceState* race, double progress) {
    if (race == nullptr || race->phase != Phase::Racing || !race->laps || *race->laps == 0)
        return {};
    return js::max(0.0, *race->laps - race->lap + (1.0 - js::max(0.0, js::min(1.0, progress))));
}

} // namespace lcd::hud
