#include "hud/race_tables.hpp"

#include "core/js_text.hpp"
#include "core/jsmath.hpp"
#include "hud/hud_format.hpp"
#include "hud/race_feed.hpp"
#include "hud/start_board.hpp"
#include "sim/lap_ring.hpp"

#include <algorithm>
#include <cmath>
#include <iterator>

namespace lcd::hud {

namespace {

using Standing = RaceState::Standing;
using Phase = RaceState::Phase;

/// In the order window
constexpr std::size_t kOrderRows = 5;
/// A gap that changed by less stays the same (s)
constexpr double kSteady = 0.05;
/// A lap by which another one comes closer (s)
constexpr double kCatches = -0.02;
/// Fighting with the player (s)
constexpr double kClose = 1.0;
/// For the time between two places without a best lap (m/s)
constexpr double kLeastSpeed = 15.0;

int sign(double x) {
    return (x > 0.0) - (x < 0.0);
}

std::string counted(int n, const char* one) {
    return std::to_string(n) + " " + one + (n == 1 ? "" : "s");
}

std::string signedText(double seconds) {
    return (seconds < 0.0 ? "−" : "+") + js::toFixed(std::abs(seconds), 2);
}

const Standing* fastestOf(const RaceState& race) {
    const Standing* out = nullptr;
    for (const Standing& it : race.order)
        if (it.best && *it.best > 0.0 && (out == nullptr || *it.best < *out->best))
            out = &it;
    return out;
}

std::optional<std::size_t> playersPlace(const RaceState& race) {
    const auto me = std::ranges::find_if(race.order, &Standing::player);
    if (me == race.order.end())
        return {};
    return static_cast<std::size_t>(me - race.order.begin());
}

/// Those that the order window has
std::vector<std::size_t> windowOf(std::size_t count, std::size_t me) {
    std::vector<std::size_t> out;
    if (count <= kOrderRows) {
        for (std::size_t i = 0; i < count; i++)
            out.push_back(i);
        return out;
    }
    constexpr std::size_t kSpan = kOrderRows - 1;
    constexpr std::size_t kBefore = (kSpan - 1) / 2;
    const std::size_t start = std::min(me > kBefore + 1 ? me - kBefore : 1, count - kSpan);
    out.push_back(0);
    for (std::size_t i = 0; i < kSpan; i++)
        out.push_back(start + i);
    return out;
}

} // namespace

std::string formatGap(double seconds, bool precise) {
    const double s = std::abs(seconds);
    if (!std::isfinite(s))
        return "--.---";
    if (s >= 100.0) {
        const int whole = static_cast<int>(std::floor(s));
        const std::string rest = std::to_string(whole % 60);
        return std::to_string(whole / 60) + ":" + (rest.size() < 2 ? "0" : "") + rest;
    }
    return js::toFixed(s, precise && s < 10.0 ? 3 : 1);
}

std::optional<std::string> raceClock(const RaceState& race) {
    if (!race.timeLeft || race.laps)
        return {};
    const int s = static_cast<int>(js::max(0.0, std::ceil(*race.timeLeft)));
    const std::string rest = std::to_string(s % 60);
    return std::to_string(s / 60) + ":" + (rest.size() < 2 ? "0" : "") + rest;
}

RaceHeader raceHeader(const RaceState& race) {
    using Flag = RaceHeader::Flag;
    RaceHeader out;
    out.lastLap = finalLap(race).player;
    const bool lights = race.phase == Phase::Lights;
    if (const auto clock = raceClock(race))
        out.counter = *clock;
    else if (!lights)
        out.counter = "Lap " + std::to_string(race.lap);
    else if (race.laps)
        out.counter = counted(*race.laps, "lap");
    if (!lights && race.laps)
        out.of = "/ " + std::to_string(*race.laps);

    const auto say = [&out](Flag flag, const char* word) {
        out.flag = flag;
        out.word = word;
    };
    if (race.phase == Phase::Finished) {
        const auto me = playersPlace(race);
        const Standing* const mine = me ? &race.order[*me] : nullptr;
        if (mine != nullptr && mine->disqualified)
            say(Flag::Disqualified, "Disqualified");
        else if (mine != nullptr && mine->out)
            say(Flag::Retired, "Retired");
        else
            say(Flag::Finish, "Finish");
    } else if (!lights) {
        if (race.safetyCar) {
            say(Flag::SafetyCar, race.safetyCar->ending ? "VSC ending" : "VSC");
            out.note = formatDeltaFit(race.safetyCar->spare, 1);
        } else if (race.yellow == Yellow::Double)
            say(Flag::DoubleYellow, "Dbl yellow");
        else if (race.yellow == Yellow::Single)
            say(Flag::Yellow, "Yellow");
        else if (race.blue)
            say(Flag::Blue, "Blue flag");
        else if (out.lastLap)
            say(Flag::FinalLap, "Final lap");
        else
            say(Flag::Green, "Green");
    }
    return out;
}

OrderWindow orderWindow(const RaceState& race, GapsTo gaps) {
    OrderWindow out;
    const auto& order = race.order;
    const std::optional<std::size_t> me = playersPlace(race);
    if (!me)
        return out;
    const Standing& mine = order[*me];
    const std::vector<std::size_t> window = windowOf(order.size(), *me);
    out.broken = window.size() > 1 && window[1] > 1;
    for (const std::size_t i : window) {
        const Standing& it = order[i];
        OrderRow row{.car = it.car,
                     .position = static_cast<int>(i) + 1,
                     .player = it.player,
                     .out = it.out,
                     .finished = it.finished,
                     .penalty = it.penalty,
                     .tyres = it.tyres,
                     .trend = 0,
                     .gap = {},
                     .last = formatLapTime(it.last)};
        if (it.out) {
            row.gap = "Out";
        } else if (race.phase == Phase::Lights || it.finished) {
            // Nothing
        } else if (gaps == GapsTo::Leader) {
            if (i > 0)
                row.gap = "+" + formatGap(it.gap, true);
        } else if (!it.player) {
            // The two next to the player as they were measured, which says how they change as well
            const bool ahead = i + 1 == *me;
            const bool behind = i == *me + 1;
            const std::optional<Split>& split = ahead ? race.splits.ahead : race.splits.behind;
            const bool measured = (ahead || behind) && split && split->car == it.car;
            const double gap = measured ? (ahead ? split->gap : -split->gap) : mine.gap - it.gap;
            row.gap = (gap >= 0.0 ? "+" : "−") + formatGap(gap, true);
            if ((ahead || behind) && split && split->grew && std::abs(*split->grew) >= kSteady)
                row.trend = (ahead ? *split->grew < 0.0 : *split->grew > 0.0) ? 1 : -1;
        }
        out.rows.push_back(std::move(row));
    }
    return out;
}

std::vector<MapCar> mapCars(const RaceState& race, double lapLength) {
    std::vector<MapCar> out;
    const std::optional<std::size_t> me = playersPlace(race);
    std::size_t first = 0;
    while (first < race.order.size() && race.order[first].out)
        first++;
    for (std::size_t i = race.order.size(); i-- > 0;) {
        const Standing& it = race.order[i];
        if (!it.player)
            out.push_back({.car = it.car,
                           .position = static_cast<int>(i) + 1,
                           .progress = it.s / lapLength,
                           .out = it.out,
                           .inPits = it.inPits,
                           .leads = i == first,
                           .laps = me ? static_cast<int>(
                                            js::round((it.distance - race.order[*me].distance) / lapLength))
                                      : 0});
    }
    return out;
}

bool darkInkOn(std::uint32_t colour) {
    const auto part = [colour](unsigned shift) { return static_cast<double>((colour >> shift) & 0xffu); };
    return 0.2126 * part(16) + 0.7152 * part(8) + 0.0722 * part(0) > 120.0;
}

std::vector<RelativeCar> relativeCars(const RaceState& race, double s, double speed, double lapLength,
                                      const LapDeltaTracker* best, std::size_t each) {
    const std::optional<std::size_t> me = playersPlace(race);
    std::vector<RelativeCar> ahead;
    std::vector<RelativeCar> behind;
    for (std::size_t i = 0; i < race.order.size(); i++) {
        const Standing& it = race.order[i];
        if (it.player)
            continue;
        // The shorter way round
        double distance = wrap(it.s - s, lapLength);
        if (distance > lapLength / 2.0)
            distance -= lapLength;
        std::optional<double> known;
        if (best != nullptr && best->hasReference())
            known = distance >= 0.0 ? best->referenceGapS(s, it.s, lapLength)
                                    : best->referenceGapS(it.s, s, lapLength);
        const double seconds =
            known && *known >= 0.0 ? *known : std::abs(distance) / js::max(kLeastSpeed, speed);
        (distance >= 0.0 ? ahead : behind)
            .push_back({.car = it.car,
                        .player = false,
                        .position = static_cast<int>(i) + 1,
                        .distance = distance,
                        .gap = distance >= 0.0 ? seconds : -seconds,
                        .laps = me ? static_cast<int>(js::round(
                                         (it.distance - race.order[*me].distance - distance) / lapLength))
                                   : 0,
                        .tyres = it.tyres,
                        .inPits = it.inPits});
    }
    std::ranges::stable_sort(ahead, {}, &RelativeCar::distance);
    std::ranges::stable_sort(behind, std::ranges::greater{}, &RelativeCar::distance);
    ahead.resize(std::min(ahead.size(), each));
    behind.resize(std::min(behind.size(), each));
    std::ranges::reverse(ahead);
    if (me)
        ahead.push_back({.car = race.order[*me].car,
                         .player = true,
                         .position = static_cast<int>(*me) + 1,
                         .distance = 0.0,
                         .gap = 0.0,
                         .laps = 0,
                         .tyres = race.order[*me].tyres,
                         .inPits = race.order[*me].inPits});
    ahead.insert(ahead.end(), behind.begin(), behind.end());
    return ahead;
}

void GapTrends::update(const std::vector<RelativeCar>& cars, int lap, std::uint64_t runId) {
    if (run_ != runId) {
        run_ = runId;
        gaps_.clear();
        grew_.clear();
    }
    if (lap_ == lap)
        return;
    lap_ = lap;
    std::map<std::size_t, double> now;
    grew_.clear();
    for (const RelativeCar& it : cars) {
        // Not one that is lapped, or that changed sides
        if (it.player || it.laps != 0)
            continue;
        now[it.car] = it.gap;
        if (const auto before = gaps_.find(it.car);
            before != gaps_.end() && sign(before->second) == sign(it.gap))
            grew_[it.car] = std::abs(it.gap) - std::abs(before->second);
    }
    gaps_ = std::move(now);
}

std::optional<double> GapTrends::of(std::size_t car) const {
    const auto it = grew_.find(car);
    return it != grew_.end() ? std::optional(it->second) : std::nullopt;
}

RelativeSheet relativeSheet(const std::vector<RelativeCar>& cars, const GapTrends& trends,
                            std::span<const std::string> codes) {
    RelativeSheet out;
    if (cars.size() <= 1)
        return out;
    const RelativeCar* catching = nullptr;
    const RelativeCar* caught = nullptr;
    const RelativeCar* nextAhead = nullptr;
    const RelativeCar* nextBehind = nullptr;
    for (const RelativeCar& it : cars) {
        RelativeSheet::Row row{.car = it.car,
                               .player = it.player,
                               .position = it.position,
                               .tyres = it.tyres,
                               .laps = {},
                               .inPits = it.inPits && !it.player,
                               .gap = {},
                               .trend = {},
                               .good = false,
                               .close = 0};
        if (!it.player) {
            const std::optional<double> grew = trends.of(it.car);
            const bool comes = grew.value_or(0.0) < kCatches;
            if (it.laps != 0)
                row.laps = (it.laps > 0 ? "+" : "−") + std::to_string(std::abs(it.laps)) + "L";
            row.gap = signedText(it.gap);
            if (grew) {
                row.trend = signedText(*grew);
                row.good = it.gap > 0.0 ? *grew < 0.0 : *grew > 0.0;
            }
            if (!it.inPits && it.laps == 0 && std::abs(it.gap) < kClose)
                row.close = it.gap > 0.0 ? 1 : -1;
            // The nearest of each: the last ahead, the first behind
            if (it.gap > 0.0) {
                nextAhead = &it;
                if (comes)
                    catching = &it;
            } else if (it.gap < 0.0) {
                if (nextBehind == nullptr)
                    nextBehind = &it;
                if (comes && caught == nullptr)
                    caught = &it;
            }
        }
        out.rows.push_back(std::move(row));
    }
    const auto rate = [&](const RelativeCar& it) {
        return js::toFixed(std::abs(trends.of(it.car).value_or(0.0)), 2) + " s/lap";
    };
    out.catching = catching != nullptr;
    out.caught = caught != nullptr;
    out.ahead = catching != nullptr    ? "Catching " + codes[catching->car] + " by " + rate(*catching)
                : nextAhead != nullptr ? codes[nextAhead->car] + " ahead " + formatGap(nextAhead->gap)
                                       : "Clear";
    if (caught != nullptr)
        out.behind = codes[caught->car] + " catching you by " + rate(*caught);
    else if (nextBehind != nullptr)
        out.behind = codes[nextBehind->car] + " behind " + formatGap(nextBehind->gap);
    return out;
}

std::array<std::string, 2> relativeSummary(const std::vector<RelativeCar>& cars,
                                           std::span<const std::string> codes) {
    std::array<std::string, 2> out;
    const auto me = std::ranges::find_if(cars, &RelativeCar::player);
    if (me == cars.end())
        return out;
    const auto say = [&](const RelativeCar& it) { return codes[it.car] + " " + formatGap(it.gap); };
    if (me != cars.begin())
        out[0] = say(*std::prev(me));
    if (std::next(me) != cars.end())
        out[1] = say(*std::next(me));
    return out;
}

StandingsWindow standingsWindow(int count, int me, int scroll) {
    if (count <= kStandingsRows + 1)
        return {};
    const int last = std::max(1, count - kStandingsRows);
    const int middle = std::max(1, std::min(last, me - kStandingsRows / 2));
    StandingsWindow out{.start = 1, .least = 1 - middle, .most = last - middle};
    out.start = middle + std::clamp(scroll, out.least, out.most);
    return out;
}

StandingsSheet standingsSheet(const RaceState& race, int scroll, std::span<const std::string> codes) {
    StandingsSheet out;
    const int count = static_cast<int>(race.order.size());
    if (count == 0)
        return out;
    const Standing* const fastest = fastestOf(race);
    const auto line = [&](int i) {
        const Standing& it = race.order[static_cast<std::size_t>(i)];
        std::string gap = i == 0 ? "Lead" : "+" + formatGap(it.interval.value_or(it.gap));
        if (!it.out && !it.finished) {
            if (it.box)
                gap = "PIT " + js::toFixed(it.box->done, 1);
            else if (it.inPits)
                gap = "PIT";
        }
        out.rows.push_back({.car = it.car,
                            .player = it.player,
                            .position = i + 1,
                            .gained = static_cast<int>(it.grid) - i,
                            .tyres = it.tyres,
                            .stops = it.stops > 0 ? counted(it.stops, "stop") : std::string(),
                            .best = formatLapTime(it.best),
                            .fastest = fastest != nullptr && it.best == fastest->best,
                            .gap = std::move(gap)});
    };
    const int start = standingsWindow(count, static_cast<int>(playersPlace(race).value_or(0)), scroll).start;
    const int end = std::min(count, start + kStandingsRows);
    line(0);
    for (int i = start; i < end; i++)
        line(i);
    out.broken = start > 1;
    if (fastest != nullptr)
        out.fastest = codes[fastest->car] + " " + formatLapTime(fastest->best);
    out.range = std::to_string(start + 1) + "–" + std::to_string(end) + " of " + std::to_string(count);
    return out;
}

const ResultSheet::Row* ResultSheet::mine() const {
    const auto me = std::ranges::find_if(rows, &Row::player);
    return me != rows.end() ? &*me : nullptr;
}

ResultSheet resultSheet(std::span<const RaceResult> results, std::optional<int> laps, bool closed) {
    using Tone = ResultSheet::Row::Tone;
    ResultSheet out;
    std::optional<double> fastest;
    for (const RaceResult& it : results)
        if (it.best && (!fastest || *it.best < *fastest))
            fastest = it.best;
    if (laps && *laps > 0)
        out.laps = counted(*laps, "lap");
    out.state = closed ? "Final" : "Provisional";
    int position = 0;
    for (const RaceResult& it : results) {
        ++position;
        const bool lost = it.out || it.disqualified;
        ResultSheet::Row row{.car = it.car,
                             .player = it.player,
                             .position = position,
                             .gained = lost ? std::nullopt
                                            : std::optional(static_cast<int>(it.grid) + 1 - position),
                             .laps = it.laps,
                             .penalty = it.disqualified ? 0.0 : it.penalty,
                             .time = {},
                             .tone = Tone::Plain,
                             .why = {},
                             .best = formatLapTime(it.best),
                             .fastest = it.best && it.best == fastest};
        if (lost && it.why)
            row.why = outWords(*it.why);
        else if (it.disqualified)
            row.why = outWords(OutReason::TrackLimits);
        if (it.disqualified)
            row.time = "DSQ";
        else if (it.out || (!it.time && closed))
            row.time = "DNF";
        else if (!it.time)
            row.time = "Running";
        else if (position > 1 && it.lapsDown > 0)
            row.time = "+" + counted(it.lapsDown, "lap");
        else if (position > 1 && it.gap)
            row.time = "+" + js::toFixed(*it.gap, 3);
        else
            row.time = formatLapTime(js::round(*it.time * 1000.0));
        row.tone = lost || (!it.time && closed) ? Tone::Lost
                   : !it.time                   ? Tone::Running
                   : it.lapsDown > 0            ? Tone::Lapped
                                                : Tone::Plain;
        if (it.player) {
            const std::string why = row.why.empty() ? "" : " · " + row.why;
            out.place = it.disqualified ? "DSQ" : it.out ? "DNF" : "P" + std::to_string(position);
            out.detail = it.disqualified ? "Disqualified" + why
                         : it.out        ? "Retired" + why
                                         : "of " + std::to_string(results.size());
            out.started = "Started P" + std::to_string(it.grid + 1);
            if (lost) {
                out.out = it.disqualified ? "Disqualified" : "Out of the race";
                out.badge = out.place + why;
                out.disqualified = it.disqualified;
                if (!closed)
                    out.state = "Race in progress";
            }
        }
        out.rows.push_back(std::move(row));
    }
    return out;
}

} // namespace lcd::hud
